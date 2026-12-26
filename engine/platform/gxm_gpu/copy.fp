uniform sampler2D picture : TEXUNIT0;
float4 main(float4 value : TEXCOORD0) : COLOR { return tex2D(picture, value.xy); }
