@vs depth_reduce_vs
void main() {
    vec2 p=vec2((gl_VertexIndex << 1) & 2,gl_VertexIndex & 2);
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
}
@end

@block depth_reduce_common
layout(binding=0) uniform sampler scene_depth_sampler;
out float reduced_depth;
void main() {
    ivec2 p=ivec2(gl_FragCoord.xy)*2;
    ivec2 end=source_size()-1;
    reduced_depth=min(min(fetch_depth(p),fetch_depth(min(p+ivec2(1,0),end))),
                      min(fetch_depth(min(p+ivec2(0,1),end)),fetch_depth(min(p+1,end))));
}
@end

@fs depth_reduce_fs
layout(binding=0) uniform texture2D scene_depth;
ivec2 source_size();
float fetch_depth(ivec2 p);
@include_block depth_reduce_common
ivec2 source_size() {return textureSize(sampler2D(scene_depth,scene_depth_sampler),0);}
float fetch_depth(ivec2 p) {return texelFetch(sampler2D(scene_depth,scene_depth_sampler),p,0).r;}
@end
@program depth_reduce depth_reduce_vs depth_reduce_fs

@fs depth_reduce_msaa_fs
layout(binding=0) uniform texture2DMS scene_depth_msaa;
ivec2 source_size();
float fetch_depth(ivec2 p);
@include_block depth_reduce_common
ivec2 source_size() {return textureSize(sampler2DMS(scene_depth_msaa,scene_depth_sampler));}
float fetch_depth(ivec2 p) {return texelFetch(sampler2DMS(scene_depth_msaa,scene_depth_sampler),p,0).r;}
@end
@program depth_reduce_msaa depth_reduce_vs depth_reduce_msaa_fs
