@ctype mat4 lv::Mat4
@ctype vec4 lv::detail::ShaderVec4
@vs water_vs
layout(binding=0) uniform water_vertex {
    mat4 view_projection;
    vec4 center;
    vec4 half_size;
};
out vec3 position_world;
void main() {
    const vec2 vertices[6]=vec2[6](vec2(-1,-1),vec2(-1,1),vec2(1,-1),
        vec2(1,-1),vec2(-1,1),vec2(1,1));
    vec2 xz=vertices[gl_VertexIndex]*half_size.xy+center.xz;
    position_world=vec3(xz.x,center.y,xz.y);
    gl_Position=view_projection*vec4(position_world,1);
}
@end
@fs water_fs
in vec3 position_world;
out vec4 frag_color;
layout(binding=1) uniform water_fragment {
    mat4 view_projection_main;
    mat4 view_projection_reflection;
    vec4 eye;
    vec4 camera_direction;
    vec4 depth_options;  // near, far, depth available, texture Y sign
    vec4 optical;        // clarity, ripple strength, time phase, low
    vec4 shallow;
    vec4 deep;
    vec4 sun_dir;
    vec4 sunlight;
};
layout(binding=0) uniform texture2D opaque_color;
layout(binding=0) uniform sampler water_linear;
layout(binding=1) uniform texture2D opaque_depth;
layout(binding=1) uniform sampler water_nearest;
layout(binding=2) uniform texture2D reflection_color;
vec2 screen_uv(vec4 camera_position) {
    vec2 ndc=camera_position.xy/max(camera_position.w,.0001);
    return vec2(ndc.x,-depth_options.w*ndc.y)*.5+.5;
}
float screen_margin(vec2 uv) {
    return min(min(uv.x,1.0-uv.x),min(uv.y,1.0-uv.y));
}
float linear_depth(float z) {
    float near=depth_options.x,far=depth_options.y;
    return camera_direction.w>.5 ? mix(near,far,z) : near*far/max(.0001,far-z*(far-near));
}
float depth_at(vec2 p) {
    return linear_depth(texture(sampler2D(opaque_depth,water_nearest),clamp(p,vec2(0),vec2(1))).r);
}
vec2 wave(vec2 p,vec2 k,float cycles,float amplitude) {
    float phase=dot(p,k)-optical.z*cycles;
    return k*(cos(phase)*amplitude);
}
void main() {
    vec3 v=camera_direction.w>.5 ? -camera_direction.xyz : normalize(eye.xyz-position_world);
    vec2 p=position_world.xz;
    vec2 warp=vec2(sin(dot(p,vec2(.102,.084))),cos(dot(p,vec2(.052,-.117))))*.42;
    vec2 slope=wave(p+warp,vec2(.86,.46),121,.035)+wave(p,vec2(-.46,1.22),176,.022)
              +wave(p-warp,vec2(1.98,-.31),240,.014);
    if (optical.w<.5) {
        slope+=wave(p+.3*warp,vec2(3.3,1.8),310,.008)+wave(p,vec2(-2.14,4.01),395,.005);
    }
    vec3 n=normalize(vec3(-slope.x*optical.y,1,-slope.y*optical.y));
    float ndv=clamp(dot(v,n),0,1);
    vec4 current=view_projection_main*vec4(position_world,1);
    vec2 uv=screen_uv(current);
    float surface_z=linear_depth(gl_FragCoord.z);
    float gap=depth_options.z>.5 ? max(0.0,depth_at(uv)-surface_z) : optical.x*.55;
    float ray_length=camera_direction.w>.5 ? 1.0 : 1.0/max(.12,dot(-v,camera_direction.xyz));
    float water_path=gap*ray_length;
    float vertical_depth=water_path*abs(v.y);
    vec3 refracted=refract(-v,n,1.0/1.333);
    float ray_step=min(3.2,vertical_depth/max(.2,-refracted.y));
    vec2 projected=screen_uv(view_projection_main*vec4(position_world+refracted*ray_step,1));
    vec2 offset=clamp(projected-uv,vec2(-.038),vec2(.038))*smoothstep(.02,.46,vertical_depth)*
        smoothstep(0.0,.065,screen_margin(uv));
    vec2 refracted_uv=clamp(uv+offset,vec2(.001),vec2(.999));
    if (depth_options.z>.5) {
        float refracted_depth=depth_at(refracted_uv);
        if (refracted_depth<surface_z+.035 || refracted_depth>depth_options.y*.95) {refracted_uv=clamp(uv,vec2(0),vec2(1));}
    }
    vec3 bottom=texture(sampler2D(opaque_color,water_linear),refracted_uv).rgb;
    float attenuation_distance=min(water_path,vertical_depth*3+1.0);
    vec3 transmittance=exp(-attenuation_distance*vec3(1.55,.62,.47)/optical.x);
    vec3 scatter=mix(shallow.rgb,deep.rgb,1.0-exp(-vertical_depth/optical.x));
    vec3 transmission=bottom*transmittance+scatter*(1.0-transmittance);

    vec2 reflect_uv=screen_uv(view_projection_reflection*vec4(position_world,1));
    float reflection_warp=smoothstep(0.0,.045,screen_margin(reflect_uv));
    reflect_uv=clamp(reflect_uv+n.xz*(.095+.035*(1.0-ndv))*reflection_warp,vec2(.002),vec2(.998));
    vec3 reflected=texture(sampler2D(reflection_color,water_linear),reflect_uv).rgb;
    float glancing=1.0-ndv;
    // Schlick Fresnel for water (IOR 1.333), with natural grazing-angle reflection.
    float fresnel=.0204+.9796*glancing*glancing*glancing*glancing*glancing;
    if (depth_options.z>.5) {fresnel*=smoothstep(.015,.31,vertical_depth);}
    float glint=pow(max(0.0,dot(reflect(-v,n),sun_dir.xyz)),390.0)*sun_dir.w*.075;
    frag_color=vec4(mix(transmission,reflected,fresnel)+sunlight.rgb*glint,1);
}
@end
@program water water_vs water_fs
