#version 450

#extension GL_GOOGLE_include_directive : require

#include "input_structures.glsl"

layout (location = 0) in vec3 inNormal;
layout (location = 1) in vec4 inColor;
layout (location = 2) in vec2 inUV;

layout (location = 0) out vec4 outFragColor;

void main() 
{
	float lightValue = max(dot(inNormal, sceneData.sunlightDirection.xyz), 0.1f);

	vec4 color = inColor * texture(colorTex,inUV);
	vec3 ambient = color.xyz *  sceneData.ambientColor.xyz;

	outFragColor = vec4(color.xyz * lightValue *  sceneData.sunlightColor.w + ambient , color.a);
}

