#version 450
layout(location=0) out vec4 color;
layout(push_constant) uniform Fade { float there; } fade;
float fx_dither(vec2 pixel) {
	return fract(52.9829189 * fract(dot(floor(pixel), vec2(0.06711056, 0.00583715))));
}

void main(){
    if(fx_dither(gl_FragCoord.xy)>=fade.there) discard;
    color=vec4(1.0,0.0,1.0,1.0);
}
