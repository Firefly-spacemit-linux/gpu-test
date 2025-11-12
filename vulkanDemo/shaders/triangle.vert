#version 450

layout(location = 0) in vec3 inPos;

// Push constants for transformation parameters
layout(push_constant) uniform PushConstants {
    float angle;        // Rotation angle
    float _pad[3];      // Padding for alignment
    vec3 colorMix;      // Color mixing values
} pc;

layout(location = 0) out vec3 fragColor;

void main() {
    // Orthographic projection parameters
    const float near = 0.1;
    const float far = 10.0;
    const float left = -1.0;
    const float right = 1.0;
    const float bottom = -1.0;
    const float top = 1.0;

    // Precompute orthographic projection matrix
    mat4 projection = mat4(
        2.0/(right-left), 0.0, 0.0, -(right+left)/(right-left),
        0.0, 2.0/(top-bottom), 0.0, -(top+bottom)/(top-bottom),
        0.0, 0.0, -2.0/(far-near), -(far+near)/(far-near),
        0.0, 0.0, 0.0, 1.0
    );

    // Simple view matrix with camera positioned at (0, 0, -0.5)
    mat4 view = mat4(1.0);
    view[3].z = -0.5;
    
    // Initialize position vector
    vec4 pos = vec4(inPos, 1.0);

#ifdef ROTATION
    // Compute rotation values once
    float c = cos(pc.angle);
    float s = sin(pc.angle);
    
    // Create Y-axis rotation matrix
    mat4 rotationMatrix = mat4(
        c,   0.0, s,   0.0,  
        0.0, 1.0, 0.0, 0.0,
        -s,  0.0, c,   0.0,
        0.0, 0.0, 0.0, 1.0
    );

    // Apply transformations in order: projection * view * rotation * position
    pos = projection * view * rotationMatrix * pos;
#else
    // Apply transformations without rotation: projection * view * position
    pos = projection * view * pos;
#endif

#ifdef EQUILATERAL
    // Flip Y coordinate if needed
    pos.y = -pos.y;
#endif

    // Set final position and pass color to fragment shader
    gl_Position = pos;
    fragColor = pc.colorMix;
}