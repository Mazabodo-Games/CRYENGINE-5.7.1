//<vertexshader>
layout(location = 0) in vec2 position;
uniform mat4 proj_matrix;
out vec2 UV;

void main() {
    gl_Position = proj_matrix * vec4(position, 0.f, 1.f);
    UV = 2.0 * (position - 0.25);
}
//</vertexshader>


//<fragmentshader>
in vec2 UV;
out vec4 color;
uniform sampler2D mapTexture;
uniform float background_alpha;

void main() {
    color = texture(mapTexture, UV);
    color.a *= background_alpha;
}
//</fragmentshader>
