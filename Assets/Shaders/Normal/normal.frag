#version 330 core
in vec3 fragNormal;
out vec4 finalColor;

// intermediary shader for creating a normal texture
void main()
{
    // convert normal from -1.0, 1.0 to color range 0.0, 1.0
    finalColor = vec4(fragNormal * 0.5 + 0.5, 1.0);
}