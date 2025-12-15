/*
 * GPU test for Spacemit
 * Copyright (C) 2025 Spacemit Co., Ltd.
 *
 */

 #include <stdlib.h>
 #include <string.h>
 #include <stdio.h>
 #include <utils_opengles.h>
 #include <pthread.h>
 #include <fcntl.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <sys/types.h>
 #include <unistd.h>
 
 #include <gbm.h>
 #include <libdrm/drm_fourcc.h>
 #include <GLES2/gl2ext.h>
 
 #include <sys/ioctl.h>
 #include <linux/dma-heap.h>
 #include <drm/drm_fourcc.h>
 #include <errno.h>
 
 #include <wayland-server-core.h>
 
 bool ready_to_render = true;
 bool render_done = false;
 pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
 pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
 
//  #define DEBUG
//  #define SAVE2FILE
#define RENDER2SCREEN
 
 static void signal_int(int signum)
 {
	 global_state.running = 0;
 }
 
 typedef struct
 {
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
 
 } UserData;
 
 #define MAX_BUFFER_PLANES 4
 struct Buffer
 {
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
 
 //
 // Initialize the shader and program object
 //
 int Init(struct Window *window)
 {
	 UserData *userData = (UserData *)window->userData;
 
	 char vertShaderSrc[] = {
		 "#version 300 es\n"
		 "layout(location = 0) in vec3 vPosition;\n"
		 "layout(location = 1) in vec2 aTexCoord;\n"
		 "layout(location = 2) in vec4 aColor;\n"
		 "out vec2 vTextureCoord;\n"
		 "out vec4 vColor;\n"
		 "uniform mat4 u_mvpMatrix;\n"
		 "void main() {\n"
		 "    gl_Position = u_mvpMatrix * vec4(vPosition, 1.0f);\n"
		 "    vTextureCoord = vec2(1.0 - aTexCoord.x, 1.0 - aTexCoord.y);\n"
		 "    vColor = aColor;\n"
		 "}\n"};
 
	 char fragShaderSrc[] = {
		 "#version 300 es\n"
		 "#extension GL_OES_EGL_image_external : require\n"
		 "#extension GL_OES_EGL_image_external_essl3 : require\n"
		 "precision mediump float;\n"
		 "uniform samplerExternalOES uSampler;\n"
		 "in vec2 vTextureCoord;\n"
		 "in vec4 vColor;\n"
		 "out vec4 outColor;\n"
		 "void main() {\n"
		 "	vec4 sampled = texture(uSampler, vTextureCoord);\n"
		 "   outColor = vec4(sampled.r, sampled.g, sampled.b, 1.0);\n"
		 "}\n"};
 
	 userData->programObject = load_program(vertShaderSrc, fragShaderSrc);
 
	 // Compute the window aspect ratio
	 float aspect = (float)window->geometry.width / (float)window->geometry.height;
 
	 float vertices[] = {
		 // Vertex            // texture
		 aspect,  1.0f, 0.0f, 1.0f, 0.0f,	// point 1
		 aspect, -1.0f, 0.0f, 1.0f, 1.0f,	// point 2
		-aspect, -1.0f, 0.0f, 0.0f, 1.0f, 	// point 3
		-aspect,  1.0f, 0.0f, 0.0f, 0.0f	// point 4
	 };
 
	 unsigned int indices[] = {
		 0, 1, 3, // The first triangle
		 1, 2, 3, // The second triangle
	 };
 
	 userData->vertices = (GLfloat *)malloc(sizeof(vertices));
	 memcpy(userData->vertices, vertices, sizeof(vertices));
 
	 userData->num_indices[0] = sizeof(indices) / sizeof(indices[0]);
 
	 // Bind Vertex Array Object (VAO) and Vertex Buffer Object (VBO), and send vertex data to GPU
	 glGenVertexArrays(1, &userData->vao);
	 glBindVertexArray(userData->vao);
 
	 glGenBuffers(1, &userData->vbo);
	 glBindBuffer(GL_ARRAY_BUFFER, userData->vbo);
	 glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), userData->vertices, GL_STATIC_DRAW);
 
	 // Copy the index array into an index buffer for OpenGL to use
	 glGenBuffers(1, &userData->ebo);
	 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, userData->ebo);
	 glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
	 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
 
	 // Set vertex pointer attribute
	 GLuint positionAttrib = glGetAttribLocation(userData->programObject, "vPosition");
	 glVertexAttribPointer(positionAttrib, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)0);
	 glEnableVertexAttribArray(positionAttrib);
 
	 // Texture position attribute
	 GLuint textureAttrib = glGetAttribLocation(userData->programObject, "aTexCoord");
	 glVertexAttribPointer(textureAttrib, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), (void *)(3 * sizeof(GLfloat)));
	 glEnableVertexAttribArray(textureAttrib);
 
	 // Generate a perspective matrix with a 60 degree FOV
	 esMatrixLoadIdentity(&userData->perspective);
	 // esPerspective(&userData->perspective, 60.0f, aspect, 1.0f, 15.0f);
	 esOrtho(&userData->perspective, -aspect, aspect, -1.0f, 1.0f, -1.0f, 1.0f);
 
	 // Generate a model view matrix to rotate/translate the cube
	 esMatrixLoadIdentity(&userData->modelview);
 
	 // Translate away from the viewer
	 // esTranslate(&userData->modelview, 0.0, 0.0, -2.0);
	 esMatrixLoadIdentity(&userData->modelview);
 
	 // Generate a mvp matrix
	 esMatrixMultiply(&userData->mvpMatrix, &userData->modelview, &userData->perspective);
 
	 return 1;
 }
 
 void Update(struct Window *window)
 {
	 struct Display *display = window->display;
	 UserData *userData = (UserData *)window->userData;
	 // Rotation angle update interval
	 static uint8_t update_interval;
	 static const uint8_t initial_update_interval = 3;
	 static const uint8_t subsequent_update_interval = 3;
	 static uint8_t call_count = 0;
	 struct timeval tv;
 
	 if (gettimeofday(&tv, NULL) == -1)
	 {
		 printf("get time of day faild.");
	 }
 
	 uint32_t time = tv.tv_sec * 1000 + tv.tv_usec / 1000;
	 // Init rotate_benchmark_time and update_interval
	 if (call_count == 0)
	 {
		 userData->rotate_benchmark_time = time;
		 update_interval = initial_update_interval;
	 }
	 // Update rotate_benchmark_time and angle
	 if (time - userData->rotate_benchmark_time > (update_interval * 1000))
	 {
		 update_interval = subsequent_update_interval;
		 userData->rotate_benchmark_time = time;
	 }
 
	 esMatrixMultiply(&userData->mvpMatrix, &userData->modelview, &userData->perspective);
 
	 call_count = 1;
 }
 
 void Draw(struct Window *window, struct wl_callback *callback, uint32_t time)
 {
 
	 struct Display *display = window->display;
 
	 UserData *userData = (UserData *)window->userData;
 
	 static const uint32_t benchmark_interval = 5;
	 struct wl_region *region;
	 struct timeval tv;
 
	 if (window->callback != callback)
	 {
		 log_error("window->callback != callback");
	 }
	 window->callback = NULL;
 
	 if (callback)
		 wl_callback_destroy(callback);
 
	 if (gettimeofday(&tv, NULL) == -1)
	 {
		 printf("get time of day faild.");
	 }
 
	 time = tv.tv_sec * 1000 + tv.tv_usec / 1000;
	 if (window->frames == 0)
		 window->benchmark_time = time;
	 if (time - window->benchmark_time > (benchmark_interval * 1000))
	 {
		 printf("%d frames in %d seconds: %f fps\n",
				window->frames,
				benchmark_interval,
				(float)window->frames / benchmark_interval);
		 window->benchmark_time = time;
		 window->frames = 0;
	 }
 
	 // Update the model view projection matrix
	 Update(window);
 
 #ifdef SAVE2FILE
	 glBindFramebuffer(GL_FRAMEBUFFER, userData->fbo[0]);
 #endif
 
	 // Set the viewport
	 glViewport(0, 0, window->geometry.width, window->geometry.height);
	 // Clear the color buffer
	 glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	 glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
 
	 // Use the program object
	 glUseProgram(userData->programObject);
 
	 // Load the MVP matrix
	 glUniformMatrix4fv(glGetUniformLocation(userData->programObject, "u_mvpMatrix"), 1, GL_FALSE, (GLfloat *)&userData->mvpMatrix.m[0][0]);
 
	 glBindVertexArray(userData->vao);
 
	 GLenum error = glGetError();
	 if (error != GL_NO_ERROR)
	 {
		 printf("OpenGL Error: %d\n", error);
	 }
 
	 // Rendering
	 glActiveTexture(GL_TEXTURE0);
	 glBindTexture(GL_TEXTURE_EXTERNAL_OES, userData->textures[userData->current_texture_index]); // Bind the correct texture
	 glUniform1i(glGetUniformLocation(userData->programObject, "uSampler"), 0);
	 glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, userData->ebo);
	 glDrawElements(GL_TRIANGLES, userData->num_indices[0], GL_UNSIGNED_INT, 0);
 
	 if (ready_to_render)
	 {
 #ifdef RENDER2SCREEN
		 // Swap buffer
		 eglSwapBuffers(display->egl.dpy, window->egl_surface);
 #endif
		 ready_to_render = false;
		 render_done = true;
		 window->frames++;
	 }
 
	 glFinish();
 }
 
 // Cleanup
 void Shutdown(void *data)
 {
 #ifdef DEBUG
	 printf("Shutting down...\n");
 #endif
	 struct Window *window = data;
	 UserData *userData = window->userData;
 
	 if (userData->vbo != 0)
	 {
		 glDeleteBuffers(1, &userData->vbo);
		 userData->vbo = 0;
	 }
 
	 if (userData->vao != 0)
	 {
		 glDeleteBuffers(1, &userData->vao);
		 userData->vao = 0;
	 }
 
	 if (userData->ebo != 0)
	 {
		 glDeleteBuffers(1, &userData->ebo);
		 userData->ebo = 0;
	 }
 
	 if (userData->vertices != NULL)
	 {
		 free(userData->vertices);
	 }
 
	 if (userData->indices != NULL)
	 {
		 free(userData->indices);
	 }
 
	 if (userData->textures != NULL)
	 {
		 free(userData->textures);
	 }
 
	 if (userData->output_textures != NULL)
	 {
		 free(userData->output_textures);
	 }
 
	 if (userData->fbo != NULL)
	 {
		 free(userData->fbo);
	 }
	 // Delete program object
	 glDeleteProgram(userData->programObject);
 #ifdef DEBUG
	 printf("done.\n");
 #endif
 }
 
 // load NV12 file
 unsigned char *load_nv12_file(const char *filepath, int width, int height, int *out_size)
 {
	 FILE *file = fopen(filepath, "rb");
	 if (!file)
	 {
		 perror("Can't open file");
		 return NULL;
	 }
 
	 int frameSize = width * height * 3 / 2; // NV12 file size
	 unsigned char *buffer = malloc(frameSize);
	 if (!buffer)
	 {
		 fclose(file);
		 perror("Memory allocation failed");
		 return NULL;
	 }
 
	 int bytesRead = fread(buffer, 1, frameSize, file);
	 fclose(file);
 
	 if (bytesRead != frameSize)
	 {
		 free(buffer);
		 perror("Failed to read file or file size does not match expectations");
		 return NULL;
	 }
 
	 if (out_size)
	 {
		 *out_size = frameSize;
	 }
	 return buffer;
 }
 
 
 bool save_buffer_to_bin(void *buffer, const char *filename, int total_size)
 {
	 fprintf(stderr, "save_buffer_to_bin, total_size = '%d'\n", total_size);
	 FILE *file = fopen(filename, "wb"); // Open file in binary write mode
	 if (!file)
	 {
		 fprintf(stderr, "Failed to open file '%s' for writing: %s\n", filename, strerror(errno));
		 return false;
	 }
 
	 size_t bytes_written = fwrite(buffer, 1, total_size, file); // Write data
 
	 if (bytes_written != total_size)
	 {
		 fprintf(stderr, "Failed to write all data to file '%s'\n", filename);
		 fclose(file);
		 return false;
	 }
 
	 fclose(file);
	 return true;
 }
 
 GLuint create_texture_dma_yuv(struct Buffer *buffer, const char *filename)
 {
	 int width = buffer->width;
	 int height = buffer->height;
 
	 // Load image data
	 int img_size;
	 unsigned char *image_data = load_nv12_file(filename, width, height, &img_size);
	 if (!image_data)
	 {
		 fprintf(stderr, "Failed to load image\n");
		 free_imageData(image_data);
		 return EXIT_FAILURE;
	 }
 
	 // 1. Allocate DMA-BUF through dma-heap
	 int dma_heap_fd = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
	 if (dma_heap_fd < 0)
	 {
		 perror("Failed to open dma_heap");
		 return -1;
	 }
 
	 struct dma_heap_allocation_data alloc_data = {
		 .len = (img_size + 4095) & ~4095, // 4KB alignment
		 .fd_flags = O_RDWR | O_CLOEXEC,
		 .heap_flags = 0};
 
	 if (ioctl(dma_heap_fd, DMA_HEAP_IOCTL_ALLOC, &alloc_data) < 0)
	 {
		 perror("Failed to allocate DMA-BUF");
		 close(dma_heap_fd);
		 return -1;
	 }
 #if defined(DEBUG)
	 fprintf(stdout, "DMA-BUF data, len: %llu, fd: %d, fd_flags: %d, heap_flags: %llu\n",
			 alloc_data.len, alloc_data.fd, alloc_data.fd_flags, alloc_data.heap_flags);
 #endif
 
	 int dma_buf_fd = alloc_data.fd;
	 close(dma_heap_fd); // No longer need dma-heap file descriptor
 
	 // 2. Map DMA-BUF to user space
	 buffer->map = mmap(NULL, img_size, PROT_READ | PROT_WRITE, MAP_SHARED, dma_buf_fd, 0);
	 if (buffer->map == MAP_FAILED)
	 {
		 perror("Failed to mmap DMA-BUF");
		 close(dma_buf_fd);
		 return -1;
	 }
 
	 // 3. Write data to buffer
	 // memset(buffer->map, 0xF0, img_size); // Fill in 0xF0 (ARGB8888 format)
	 memcpy(buffer->map, image_data, img_size);
 
	 // 4. Cancel mapping
	 // munmap(buffer->map, img_size);
 
	 int uv_plane_offset = width * height;	   // UV plane offset
	 int aligned_uv_pitch = (width + 63) & ~63; // alignment
 
	 // Configure EGL attributes for single-plane NV12
	 EGLint attribs[] = {
		 EGL_WIDTH, width,
		 EGL_HEIGHT, height,
		 EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_NV12,
		 EGL_DMA_BUF_PLANE0_FD_EXT, dma_buf_fd, // Y plane
		 EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,	   // Y plane offset
		 EGL_DMA_BUF_PLANE0_PITCH_EXT, width,   // Y plane pitch
 
		 EGL_DMA_BUF_PLANE1_FD_EXT, dma_buf_fd,			// UV plane (same FD)
		 EGL_DMA_BUF_PLANE1_OFFSET_EXT, uv_plane_offset, // UV plane offset
		 EGL_DMA_BUF_PLANE1_PITCH_EXT, aligned_uv_pitch, // UV plane pitch
		 EGL_NONE};
 
	 PFNEGLCREATEIMAGEKHRPROC create_image;
	 create_image = (void *)eglGetProcAddress("eglCreateImageKHR");
	 EGLImageKHR egl_image = create_image(buffer->display->egl.dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT,
										  NULL, attribs);
 
	 const char *extensions = glGetString(GL_EXTENSIONS);
	 if (strstr(extensions, "GL_OES_EGL_image_external") == NULL)
	 {
		 fprintf(stderr, "Error: GL_OES_EGL_image_external extension not supported!\n");
		 return -1;
	 }
 
	 if (egl_image == EGL_NO_IMAGE_KHR)
	 {
		 fprintf(stderr, "EGLImageKHR creation failed, eglGetError():0x%x\n", eglGetError());
		 return false;
	 }
 
	 GLuint ex_texture;
	 glGenTextures(1, &ex_texture);
	 glBindTexture(GL_TEXTURE_EXTERNAL_OES, ex_texture);
	 glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	 glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	 glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	 glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
 
	 PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_texture_2d; // for openGL ES2.0
	 image_target_texture_2d = (void *)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	 image_target_texture_2d(GL_TEXTURE_EXTERNAL_OES, egl_image);
 #if defined(DEBUG)
	 fprintf(stdout, "debug:image_target_texture_2d: glGetError(): %d\n", glGetError());
 #endif
	 glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
	 return ex_texture;
 }
 
 GLuint create_texture_dma_rgb(struct Buffer *buffer)
 {
	 int width = buffer->width;
	 int height = buffer->height;
	 int nrChannels = 4;
 
	 int img_size = width * height * nrChannels;
	 // 1. Allocate DMA-BUF through dma-heap
	 int dma_heap_fd = open("/dev/dma_heap/system", O_RDWR | O_CLOEXEC);
	 if (dma_heap_fd < 0)
	 {
		 perror("Failed to open dma_heap");
		 return -1;
	 }
 
	 struct dma_heap_allocation_data alloc_data = {
		 .len = img_size,
		 .fd_flags = O_RDWR | O_CLOEXEC,
		 .heap_flags = 0};
 
	 if (ioctl(dma_heap_fd, DMA_HEAP_IOCTL_ALLOC, &alloc_data) < 0)
	 {
		 perror("Failed to allocate DMA-BUF");
		 close(dma_heap_fd);
		 return -1;
	 }
 
	 fprintf(stdout, "DMA-BUF data, len: %llu, fd: %d, fd_flags: %d, heap_flags: %llu\n",
			 alloc_data.len, alloc_data.fd, alloc_data.fd_flags, alloc_data.heap_flags);
 
	 int dma_buf_fd = alloc_data.fd;
	 close(dma_heap_fd); // No longer need dma-heap file descriptor
 
	 // 2. Map DMA-BUF to user space
	 buffer->map = mmap(NULL, img_size, PROT_READ | PROT_WRITE, MAP_SHARED, dma_buf_fd, 0);
	 if (buffer->map == MAP_FAILED)
	 {
		 perror("Failed to mmap DMA-BUF");
		 close(dma_buf_fd);
		 return -1;
	 }
 
	 // 3. Write data to buffer
	 // memset(*buffer, 0xF0, img_size); // Fill in 0xF0 (ARGB8888 format)
	 // memcpy(*buffer, image_data, img_size);
 
	 // 4. Cancel mapping
	 // munmap(buffer, img_size);
 
	 EGLint attribs[] = {
		 EGL_WIDTH, width,
		 EGL_HEIGHT, height,
		 EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_ARGB8888,
		 EGL_DMA_BUF_PLANE0_FD_EXT, dma_buf_fd,
		 EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
		 EGL_DMA_BUF_PLANE0_PITCH_EXT, width * nrChannels,
		 EGL_NONE};
 
	 PFNEGLCREATEIMAGEKHRPROC create_image;
	 create_image = (void *)eglGetProcAddress("eglCreateImageKHR");
	 EGLImageKHR egl_image = create_image(buffer->display->egl.dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT,
										  NULL, attribs);
 
	 if (egl_image == EGL_NO_IMAGE_KHR)
	 {
		 fprintf(stderr, "EGLImageKHR creation failed, eglGetError():0x%x\n", eglGetError());
		 return false;
	 }
 
	 GLuint ex_texture;
	 glGenTextures(1, &ex_texture);
	 glBindTexture(GL_TEXTURE_2D, ex_texture);
	 glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	 glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	 glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	 glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
 
	 PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_texture_2d; // for openGL ES2.0
	 image_target_texture_2d = (void *)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	 image_target_texture_2d(GL_TEXTURE_2D, egl_image);
 #if defined(DEBUG)
	 fprintf(stdout, "debug: image_target_texture_2d: glGetError(): %d\n", glGetError());
 #endif
	 glBindTexture(GL_TEXTURE_2D, 0);
	 return ex_texture;
 }
 
 // Define a structure to store image data
 typedef struct
 {
	 unsigned char *data;
	 int width;
	 int height;
	 int nrChannels;
	 int size;
 } ImageData;
 
 // Texture update thread function
 void *texture_update_thread(void *arg)
 {
	 struct Buffer *buffer = (struct Buffer *)arg;
 
	 char *file_names[] = {"/usr/data/1.nv12", "/usr/data/2.nv12", "/usr/data/3.nv12"};
	 int num_imgs = sizeof(file_names) / sizeof(file_names[0]);
	 ImageData images[num_imgs];
	 for (int i = 0; i < num_imgs; ++i)
	 {
		 images[i].data = load_nv12_file(file_names[i], 1920, 1080, &images[i].size);
		 if (images[i].data == NULL)
		 {
			 fprintf(stderr, "Failed to load image %d.\n", i);
			 exit(EXIT_FAILURE);
		 }
	 }
 
	 int current_image_index = 0;
	 while (global_state.running)
	 {
		 current_image_index = (current_image_index + 1) % num_imgs;
		 // Update buffer ->map content
		 if (images[current_image_index].data != NULL && render_done)
		 {
			 render_done = false;
			 pthread_mutex_lock(&mtx);
			 memcpy(buffer->map, images[current_image_index].data, images[current_image_index].size);
			 ready_to_render = 1;
			 pthread_cond_signal(&cv);
			 pthread_mutex_unlock(&mtx);
		 }
		 sleep(1);
	 }
 
	 return NULL;
 }
 
 static int handle_events(int fd, uint32_t mask, void *data)
 {
	 struct Display *display = data;
	 if (wl_display_dispatch_pending(display->display) == -1)
	 {
		 global_state.running = false;
	 }
	 return 0;
 }
 
 int main(int argc, char **argv)
 {
	 struct sigaction sigint;
	 struct Display display = {0};
	 struct Window window = {0};
	 int i, ret = 0;
 
	 window.display = &display;
	 display.window = &window;
	 window.geometry.width = 1920;
	 window.geometry.height = 1080;
	 window.window_size = window.geometry;
	 window.buffer_size = 0;
	 window.frame_sync = 1;
	 window.delay = 0;
	 window.fullscreen = 1;

	 window.userData = malloc(sizeof(UserData));

	 // Parse command line arguments
	 for (i = 1; i < argc; i++)
	 {
		 if (strcmp("-d", argv[i]) == 0 && i + 1 < argc)
			 window.delay = atoi(argv[++i]);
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
		 else if (strcmp("-h", argv[i]) == 0)
			 usage(EXIT_SUCCESS);
		 else
			 usage(EXIT_FAILURE);
	 }

	 if (create_window(&window, &display, ret) == -1)
	 {
		 fprintf(stderr, "create window faild!");
		 destroy_window(&window, &display);
		 Shutdown(&window);
		 return -1;
	 }
 
	 if (!Init(&window))
	 {
		 fprintf(stderr, "init openGL faild!");
		 return -1;
	 }
 #if defined(DEBUG)
	 fprintf(stderr, "init openGL success.\n");
 #endif
 
	 char *file_names[] = {"/usr/data/1.nv12",
						   "/usr/data/2.nv12",
						   "/usr/data/3.nv12"};
	 UserData *userData = window.userData;
	 userData->textures = malloc(3 * sizeof(GLuint)); // Allocate space for 3 textures
	 userData->current_texture_index = 0;
 
	 struct Buffer buffer;
	 buffer.display = &display;
	 buffer.width  = 1920;
	 buffer.height = 1080;
	 userData->textures[0] = create_texture_dma_yuv(&buffer, file_names[0]);
 
 #ifdef SAVE2FILE
	 struct Buffer buffer_out;
	 buffer_out.width  = 1920;
	 buffer_out.height = 1080;
	 buffer_out.display = &display;
	 // void *buffer_out = NULL;
	 userData->fbo = malloc(1 * sizeof(GLuint));				// Allocate space for 1 fbo
	 userData->output_textures = malloc(1 * sizeof(GLuint)); // Allocate space for 1 textures
	 userData->output_textures[0] = create_texture_dma_rgb(&buffer_out);
	 glGenFramebuffers(1, &userData->fbo[0]);
	 glBindFramebuffer(GL_FRAMEBUFFER, userData->fbo[0]);
	 glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, userData->output_textures[0], 0);
 #endif
	 pthread_t buf_tid, draw_tid;
	 // Create texture update thread
	 if (pthread_create(&buf_tid, NULL, &texture_update_thread, &buffer) != 0)
	 {
		 perror("Failed to create texture update thread");
		 return EXIT_FAILURE;
	 }
 
 #ifndef USE_PBUFFER
	 // Create an event loop
	 struct wl_event_loop *event_loop = wl_display_get_event_loop(display.display);
	 if (!event_loop)
	 {
		 fprintf(stderr, "Failed to get Wayland event loop\n");
		 return EXIT_FAILURE;
	 }
	 wl_event_loop_add_fd(event_loop, wl_display_get_fd(display.display), 1, handle_events, &display);
 #endif
	 // Handling SIGINT signals (usually interrupt signals triggered by pressing Ctrl+C)
	 sigint.sa_handler = signal_int;
	 sigemptyset(&sigint.sa_mask);
	 sigint.sa_flags = SA_RESETHAND;
	 sigaction(SIGINT, &sigint, NULL);

	 char output_file_name[20];
	 i = 0;
	 while (global_state.running && ret != -1)
	 {
		 Draw(&window, NULL, 0);
#ifdef SAVE2FILE
		 sprintf(output_file_name, "./test-buffer%d.bin", i);
		 save_buffer_to_bin(buffer_out.map, output_file_name, buffer_out.width * buffer_out.height * 4);
		 i += 1;
		 i = i % 4;
#endif
		 // Check if render time has expired
		 check_render_time_limit();
	 }
 
	 if (pthread_join(buf_tid, NULL) != 0)
	 {
		 fprintf(stderr, "Failed to join texture update thread");
		 return EXIT_FAILURE;
	 }
 
 #if defined(DEBUG)
	 fprintf(stdout, "simple-egl exiting\n");
 #endif
	 pthread_mutex_destroy(&mtx);
	 pthread_cond_destroy(&cv);
#ifndef USE_PBUFFER
	 destroy_window(&window, &display);
#endif
	 Shutdown(&window);
 
	 return 0;
 }
 
