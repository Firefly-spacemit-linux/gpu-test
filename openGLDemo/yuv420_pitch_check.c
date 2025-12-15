/*
 * GPU test for Spacemit
 * Copyright (C) 2025 Spacemit Co., Ltd.
 *
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <utils_opengles.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <fcntl.h>
#include <gbm.h>
#include <libdrm/drm_fourcc.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <linux/dma-heap.h>
#include <unistd.h>
#include <wayland-server-core.h>

#define MAX_BUFFER_PLANES 4

// Forward declaration of UserData
typedef struct UserData UserData;

struct Buffer {
  struct Display *display;
  struct wl_buffer *buffer;
  int busy;

  void *map;
  void *map_data;

  int width;
  int height;
  int format;
  uint64_t modifier;
  int plane_count;
  int dmabuf_fds[MAX_BUFFER_PLANES];
  uint32_t strides[MAX_BUFFER_PLANES];
  uint32_t offsets[MAX_BUFFER_PLANES];

  EGLImageKHR egl_image;
  GLuint gl_texture;
  GLuint gl_fbo;
};

// User data structure
struct UserData {
  // Handle to a program object
  GLuint programObject;
  // Uniform locations
  GLint mvpLoc;
  // Vertex data
  GLfloat *vertices;
  GLuint *indices;
  int num_indices[2];
  // Rotation angle
  GLfloat angle;
  uint32_t rotate_benchmark_time;
  // MVP matrix
  ESMatrix mvpMatrix;
  ESMatrix perspective;
  ESMatrix modelview;
  // vertex array, buffer
  GLuint vao, vbo, ebo, lineEbo;
  GLuint textureID;

  GLuint *textures;
  GLuint *output_textures;
  GLuint *fbo;
  int current_texture_index;
};

//
// Initialize the shader and program object
//
int Init(struct Window *window) {
  UserData *userData = (UserData *)window->userData;

  char vertShaderSrc[] = {
    "#version 300 es\n"
    "layout(location = 0) in vec3 vPosition;\n"
    "layout(location = 1) in vec2 aTexCoord;\n"
    "out vec2 vTextureCoord;\n"
    "void main() {\n"
    "    gl_Position = vec4(vPosition, 1.0f);\n"
    "    vTextureCoord = aTexCoord;\n"
    "}\n"};

  // Simplified fragment shader to just display the Y channel
  char fragShaderSrc[] = {
    "#version 300 es\n"
    "#extension GL_OES_EGL_image_external : require\n"
    "#extension GL_OES_EGL_image_external_essl3 : require\n"
    "precision mediump float;\n"
    "uniform samplerExternalOES uSampler;\n"
    "in vec2 vTextureCoord;\n"
    "out vec4 outColor;\n"
    "void main() {\n"
    "	vec4 sampled = texture(uSampler, vTextureCoord);\n"
    "   outColor = vec4(sampled.r, sampled.g, sampled.b, 1.0);\n"
    "}\n"};

  userData->programObject = load_program(vertShaderSrc, fragShaderSrc);

  // Compute the window aspect ratio
  float aspect = (float)window->geometry.width / (float)window->geometry.height;

  // Make sure the quad covers the entire screen
  float vertices[] = {
      // Vertex positions     // Texture coordinates
      1.0f,  1.0f,  0.0f, 1.0f, 0.0f, // Top right
      1.0f,  -1.0f, 0.0f, 1.0f, 1.0f, // Bottom right
      -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, // Bottom left
      -1.0f, 1.0f,  0.0f, 0.0f, 0.0f  // Top left
  };

  unsigned int indices[] = {
      0, 1, 3, // First triangle
      1, 2, 3  // Second triangle
  };

  userData->vertices = (GLfloat *)malloc(sizeof(vertices));
  memcpy(userData->vertices, vertices, sizeof(vertices));

  userData->num_indices[0] = sizeof(indices) / sizeof(indices[0]);

  // Bind Vertex Array Object (VAO) and Vertex Buffer Object (VBO), and send
  // vertex data to GPU
  glGenVertexArrays(1, &userData->vao);
  glBindVertexArray(userData->vao);

  glGenBuffers(1, &userData->vbo);
  glBindBuffer(GL_ARRAY_BUFFER, userData->vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), userData->vertices,
               GL_STATIC_DRAW);

  // Copy the index array into an index buffer for OpenGL to use
  glGenBuffers(1, &userData->ebo);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, userData->ebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices,
               GL_STATIC_DRAW);

  // Set vertex position attribute
  GLuint positionAttrib =
      glGetAttribLocation(userData->programObject, "vPosition");
  glVertexAttribPointer(positionAttrib, 3, GL_FLOAT, GL_FALSE,
                        5 * sizeof(GLfloat), (void *)0);
  glEnableVertexAttribArray(positionAttrib);

  // Set texture coordinate attribute
  GLuint textureAttrib =
      glGetAttribLocation(userData->programObject, "aTexCoord");
  glVertexAttribPointer(textureAttrib, 2, GL_FLOAT, GL_FALSE,
                        5 * sizeof(GLfloat), (void *)(3 * sizeof(GLfloat)));
  glEnableVertexAttribArray(textureAttrib);

  // Generate identity matrix for orthographic projection (no transformation)
  esMatrixLoadIdentity(&userData->perspective);
  esMatrixLoadIdentity(&userData->modelview);
  esMatrixMultiply(&userData->mvpMatrix, &userData->modelview,
                   &userData->perspective);

  return 1;
}

void Draw(struct Window *window, struct wl_callback *callback, uint32_t time) {
  struct Display *display = window->display;
  UserData *userData = (UserData *)window->userData;

  static const uint32_t benchmark_interval = 5;
  struct wl_region *region;
  struct timeval tv;

  if (window->callback != callback) {
    log_error("window->callback != callback");
  }
  window->callback = NULL;

  if (callback)
    wl_callback_destroy(callback);

  if (gettimeofday(&tv, NULL) == -1) {
    printf("get time of day failed.");
  }

  time = tv.tv_sec * 1000 + tv.tv_usec / 1000;
  if (window->frames == 0)
    window->benchmark_time = time;
  if (time - window->benchmark_time > (benchmark_interval * 1000)) {
    printf("%d frames in %d seconds: %f fps\n", window->frames,
           benchmark_interval, (float)window->frames / benchmark_interval);
    window->benchmark_time = time;
    window->frames = 0;
  }

  // Set the viewport
  glViewport(0, 0, window->geometry.width, window->geometry.height);
  // Clear the color buffer with a distinctive color to see if clearing works
  glClearColor(0.2f, 0.3f, 0.3f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  // Use the program object
  glUseProgram(userData->programObject);

  // Check for OpenGL errors
  GLenum error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glUseProgram: %d\n", error);
  }

  glBindVertexArray(userData->vao);

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glBindVertexArray: %d\n", error);
  }

  // Rendering
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES,
                userData->textures[0]); // Bind the texture

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glBindTexture: %d\n", error);
  }

  glUniform1i(glGetUniformLocation(userData->programObject, "uSampler"), 0);

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glUniform1i: %d\n", error);
  }

  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, userData->ebo);

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glBindBuffer: %d\n", error);
  }

  glDrawElements(GL_TRIANGLES, userData->num_indices[0], GL_UNSIGNED_INT, 0);

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after glDrawElements: %d\n", error);
  }

  // Swap buffer
  eglSwapBuffers(display->egl.dpy, window->egl_surface);

  error = glGetError();
  if (error != GL_NO_ERROR) {
    printf("OpenGL Error after eglSwapBuffers: %d\n", error);
  }

  window->frames++;
  glFinish();
}

// Cleanup
void Shutdown(void *data) {
  struct Window *window = data;
  UserData *userData = window->userData;

  if (userData->vbo != 0) {
    glDeleteBuffers(1, &userData->vbo);
    userData->vbo = 0;
  }

  if (userData->vao != 0) {
    glDeleteBuffers(1, &userData->vao);
    userData->vao = 0;
  }

  if (userData->ebo != 0) {
    glDeleteBuffers(1, &userData->ebo);
    userData->ebo = 0;
  }

  if (userData->vertices != NULL) {
    free(userData->vertices);
  }

  if (userData->indices != NULL) {
    free(userData->indices);
  }

  if (userData->textures != NULL) {
    free(userData->textures);
  }

  if (userData->output_textures != NULL) {
    free(userData->output_textures);
  }

  if (userData->fbo != NULL) {
    free(userData->fbo);
  }
  // Delete program object
  glDeleteProgram(userData->programObject);
}

GLuint create_dma_yuv(struct Buffer *buffer, int aligned_pitch) {
  int width = buffer->width;
  int height = buffer->height;
  int img_size;

  // Calculate proper image size with alignment
  int y_plane_size = width * height;
  int uv_plane_offset =
      (y_plane_size + aligned_pitch - 1) & ~(aligned_pitch - 1);
  int aligned_width = (width + aligned_pitch - 1) & ~(aligned_pitch - 1);
  int aligned_uv_pitch = aligned_width;
  int uv_plane_size = aligned_uv_pitch * height / 2;
  img_size = uv_plane_offset +
             ((uv_plane_size + aligned_pitch - 1) & ~(aligned_pitch - 1));
#ifdef DEBUG
  printf("Creating YUV texture: %dx%d, aligned_width: %d, aligned_pitch: %d\n",
         width, height, aligned_width, aligned_pitch);
  printf("Y plane size: %d, UV plane offset: %d, UV plane size: %d, Total "
         "size: %d\n",
         y_plane_size, uv_plane_offset, uv_plane_size, img_size);
#endif
  // 1. Allocate DMA-BUF through dma-heap
  int dma_heap_fd = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
  if (dma_heap_fd < 0) {
    perror("Failed to open dma_heap");
    return -1;
  }

  struct dma_heap_allocation_data alloc_data = {.len = (img_size + 4095) &
                                                       ~4095, // 4KB alignment
                                                .fd_flags = O_RDWR | O_CLOEXEC,
                                                .heap_flags = 0};

  if (ioctl(dma_heap_fd, DMA_HEAP_IOCTL_ALLOC, &alloc_data) < 0) {
    perror("Failed to allocate DMA-BUF");
    close(dma_heap_fd);
    return -1;
  }
#ifdef DEBUG
  printf("Allocated DMA-BUF: fd=%d, len=%llu\n", alloc_data.fd, alloc_data.len);
#endif
  int dma_buf_fd = alloc_data.fd;
  close(dma_heap_fd); // No longer need dma-heap file descriptor

  // 2. Map DMA-BUF to user space
  buffer->map = mmap(NULL, alloc_data.len, PROT_READ | PROT_WRITE, MAP_SHARED,
                     dma_buf_fd, 0);
  if (buffer->map == MAP_FAILED) {
    perror("Failed to mmap DMA-BUF");
    close(dma_buf_fd);
    return -1;
  }

  // 3. Generate YUV420 data and write to buffer
  // Generate Y plane (luminance)
  unsigned char *y_plane = (unsigned char *)buffer->map;
#ifdef HORIZONTAL_GRADIENT
  for (int i = 0; i < height; i++) {
    for (int j = 0; j < width; j++) {
      // Create a horizontal gradient from black to white
      y_plane[i * aligned_width + j] = (unsigned char)((j * 255) / width);
    }
  }
#else
  for (int i = 0; i < height; i++) {
    for (int j = 0; j < width; j++) {
      // Create a checkerboard pattern
      if (((i / 32) + (j / 32)) % 2 == 0) {
        y_plane[i * aligned_width + j] = 255; // White
      } else {
        y_plane[i * aligned_width + j] = 0; // Black
      }
    }
  }
#endif
  // Generate UV plane (chrominance) - Solid gray (no color)
  unsigned char *uv_plane = (unsigned char *)buffer->map + uv_plane_offset;
  for (int i = 0; i < height / 2; i++) {
    for (int j = 0; j < width / 2; j++) {
      // Set UV values to neutral (gray)
      int idx = i * aligned_width + j * 2;
      uv_plane[idx] = 128;     // U component (128 is neutral)
      uv_plane[idx + 1] = 128; // V component (128 is neutral)
    }
  }

  // Zero out any padding bytes
  int total_used_size = uv_plane_offset + uv_plane_size;
  if (alloc_data.len > total_used_size) {
    memset((char *)buffer->map + total_used_size, 0,
           alloc_data.len - total_used_size);
  }
#ifdef DEBUG
  printf("Generated YUV data successfully\n");
  printf("Sample Y values at row 0: %d, %d, %d, %d\n", y_plane[0], y_plane[1],
         y_plane[2], y_plane[3]);
  printf("Sample Y values at row 1: %d, %d, %d, %d\n", y_plane[aligned_width],
         y_plane[aligned_width + 1], y_plane[aligned_width + 2],
         y_plane[aligned_width + 3]);
  printf("Sample UV values: %d, %d, %d, %d\n", uv_plane[0], uv_plane[1],
         uv_plane[2], uv_plane[3]);
#endif
  // 4. Configure EGL attributes for single-plane NV12 with corrected values
  EGLint attribs[] = {
      EGL_WIDTH, width,
      EGL_HEIGHT, height,
      EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_NV12,
      EGL_DMA_BUF_PLANE0_FD_EXT, dma_buf_fd, // Y plane
      EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0, // Y plane offset
      EGL_DMA_BUF_PLANE0_PITCH_EXT, aligned_width, // Y plane pitch (using aligned width)

      EGL_DMA_BUF_PLANE1_FD_EXT, dma_buf_fd, // UV plane (same FD)
      EGL_DMA_BUF_PLANE1_OFFSET_EXT, uv_plane_offset, // Corrected UV plane offset
      EGL_DMA_BUF_PLANE1_PITCH_EXT, aligned_width, // Corrected UV plane pitch (using aligned width)
      EGL_NONE};

  PFNEGLCREATEIMAGEKHRPROC create_image;
  create_image = (void *)eglGetProcAddress("eglCreateImageKHR");
  EGLImageKHR egl_image = create_image(buffer->display->egl.dpy, EGL_NO_CONTEXT,
                                       EGL_LINUX_DMA_BUF_EXT, NULL, attribs);

  if (egl_image == EGL_NO_IMAGE_KHR) {
    EGLint error = eglGetError();
    fprintf(stderr, "EGLImageKHR creation failed, eglGetError():0x%x\n", error);

    // Additional error information for debugging
    if (error == EGL_BAD_ALLOC) {
      fprintf(stderr,
              "EGL_BAD_ALLOC: System likely ran out of resources. "
              "Check if the resolution is supported by your hardware.\n");
    }

    // Clean up resources
    munmap(buffer->map, alloc_data.len);
    close(dma_buf_fd);
    return -1;
  }

  printf("Created EGLImage successfully\n");

  // Store the EGL image in the buffer
  buffer->egl_image = egl_image;

  // Create OpenGL texture from EGL image
  GLuint ex_texture;
  glGenTextures(1, &ex_texture);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES, ex_texture);
  glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);

  PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_texture_2d;
  image_target_texture_2d =
      (void *)eglGetProcAddress("glEGLImageTargetTexture2DOES");
  image_target_texture_2d(GL_TEXTURE_EXTERNAL_OES, egl_image);

  // Check for OpenGL errors
  GLenum error = glGetError();
  if (error != GL_NO_ERROR) {
    fprintf(stderr, "OpenGL error after creating texture: %d\n", error);
  }

  glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
#ifdef DEBUG
  printf("Created OpenGL texture: %d\n", ex_texture);
#endif
  return ex_texture;
}

static void signal_int(int signum) { global_state.running = 0; }

static int handle_events(int fd, uint32_t mask, void *data) {
  struct Display *display = data;
  if (wl_display_dispatch_pending(display->display) == -1) {
    global_state.running = false;
  }
  return 0;
}

// Rename usage function to avoid conflict
void usage_yuv420(int error_code) {
  fprintf(stderr, "Usage: yuv420_pitch_check [OPTIONS]\n\n"
                  "  -d <delay>\tDelay value (default: 0)\n"
                  "  -f <fullscreen>\tFullscreen display (default: 0)\n"
                  "  -m <maximized>\tMaximized display (default: 0)\n"
                  "  -o <opaque>\tCreate an opaque surface (default: 0)\n"
                  "  -s <buffer_size>\tEGL configuration using 16bpp (16 bit color mode) (default: 0)\n"
                  "  -b <frame_sync>\tEnable frame synchronization (default: 1)\n"
                  "  -p <pitch>\tAligned pitch value (default: 4)\n"
                  "  -w <width>\tWindow width (default: 1920)\n"
                  "  -h <height>\tWindow height (default: 1080)\n"
                  "  -t <seconds>\tRender time in seconds (0 = infinite)\n"
                  "  --help\t\tThis help text\n\n");

  exit(error_code);
}

int main(int argc, char **argv) {
  struct sigaction sigint;
  struct Display display = {0};
  struct Window window = {0};
  int i, ret = 0;
  int aligned_pitch = 4; // Default aligned pitch value
  int width = 1920; // Default window width
  int height = 1080; // Default window height

  // Parse command line arguments
  for (i = 1; i < argc; i++) {
    if (strcmp("-d", argv[i]) == 0 && i + 1 < argc)
      window.delay = atoi(argv[++i]);
    else if (strcmp("-p", argv[i]) == 0 && i + 1 < argc)
      aligned_pitch = atoi(argv[++i]);
    else if (strcmp("-w", argv[i]) == 0 && i + 1 < argc)
      width = atoi(argv[++i]);
    else if (strcmp("-h", argv[i]) == 0 && i + 1 < argc)
      height = atoi(argv[++i]);
    else if (strcmp("-f", argv[i]) == 0)
      // Set full screen display
      window.fullscreen = 1;
    else if (strcmp("-m", argv[i]) == 0)
      // Maximization mode
      window.maximized = 1;
    else if (strcmp("-o", argv[i]) == 0)
      // Create an opaque surface
      window.opaque = 1;
    else if (strcmp("-s", argv[i]) == 0)
      //  EGL configuration using 16bpp (16 bit color mode)
      window.buffer_size = 16;
    else if (strcmp("-b", argv[i]) == 0)
      window.frame_sync = 0;
    else if (strcmp("-t", argv[i]) == 0 && i + 1 < argc)
      // Set render time limit
      render_time_limit = atof(argv[++i]);
    else if (strcmp("--help", argv[i]) == 0)
      usage_yuv420(EXIT_SUCCESS);
    else
      usage_yuv420(EXIT_FAILURE);
  }

  printf("Using aligned pitch: %d\n", aligned_pitch);

  window.display = &display;
  display.window = &window;
  window.geometry.width = width;
  window.geometry.height = height;
  window.window_size = window.geometry;

  window.userData = malloc(sizeof(UserData));

  if (create_window(&window, &display, ret) == -1) {
    fprintf(stderr, "create window failed!");
    destroy_window(&window, &display);
    free(window.userData);
    return -1;
  }

  if (!Init(&window)) {
    fprintf(stderr, "init openGL failed!");
    destroy_window(&window, &display);
    free(window.userData);
    return -1;
  }

  // Create buffer and texture
  struct Buffer buffer = {0};
  buffer.display = &display;
  buffer.width = width;
  buffer.height = height;

  UserData *userData = window.userData;
  userData->textures =
      malloc(1 * sizeof(GLuint)); // Allocate space for 1 texture
  userData->textures[0] = create_dma_yuv(&buffer, aligned_pitch);
  if (userData->textures[0] == -1) {
    fprintf(stderr, "Failed to create YUV texture\n");
    Shutdown(&window);
    destroy_window(&window, &display);
    free(window.userData);
    free(userData->textures);
    return -1;
  }

  printf("Successfully created YUV texture with aligned pitch %d\n",
         aligned_pitch);

  // Handling SIGINT signals (usually interrupt signals triggered by pressing
  // Ctrl+C)
  sigint.sa_handler = signal_int;
  sigemptyset(&sigint.sa_mask);
  sigint.sa_flags = SA_RESETHAND;
  sigaction(SIGINT, &sigint, NULL);

#ifndef USE_PBUFFER
  // Create an event loop
  struct wl_event_loop *event_loop = wl_display_get_event_loop(display.display);
  if (!event_loop) {
    fprintf(stderr, "Failed to get Wayland event loop\n");
    Shutdown(&window);
    destroy_window(&window, &display);
    free(window.userData);
    free(userData->textures);
    return EXIT_FAILURE;
  }
  wl_event_loop_add_fd(event_loop, wl_display_get_fd(display.display), 1,
                       handle_events, &display);
#endif

  // Main rendering loop
  while (global_state.running && ret != -1) {
    Draw(&window, NULL, 0);
    // Check if render time has expired
    check_render_time_limit();
  }

  // Cleanup
  if (buffer.egl_image != EGL_NO_IMAGE_KHR) {
    eglDestroyImage(display.egl.dpy, buffer.egl_image);
  }

  if (buffer.map) {
    munmap(buffer.map, 4096); // Use appropriate size
  }

  Shutdown(&window);
  destroy_window(&window, &display);
  free(window.userData);
  free(userData->textures);

  return 0;
}
