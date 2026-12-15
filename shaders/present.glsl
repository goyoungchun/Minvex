@ctype vec4 lv::detail::ShaderVec4
@vs present_vs
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexIndex << 1) & 2,gl_VertexIndex & 2);
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
    uv=vec2(p.x,1.0-p.y);
}
@end
@fs present_fs
layout(binding=0) uniform texture2D rendered_texture;
layout(binding=0) uniform sampler rendered_sampler;
in vec2 uv;
out vec4 frag_color;
void main() {frag_color=texture(sampler2D(rendered_texture,rendered_sampler),uv);}
@end
@program present present_vs present_fs
@block post_color
layout(binding=0) uniform texture2D rendered_texture;
layout(binding=0) uniform sampler rendered_sampler;
vec3 scene_color(vec2 uv) {
    return textureLod(sampler2D(rendered_texture,rendered_sampler),uv,0.0).rgb;
}
float edge_luma(vec3 color) {
    return sqrt(max(dot(color,vec3(.2126,.7152,.0722)),0.0));
}
vec3 fxaa(vec2 uv, vec2 pixel, vec3 center) {
    vec3 nw=scene_color(uv+vec2(-1,-1)*pixel);
    vec3 ne=scene_color(uv+vec2(1,-1)*pixel);
    vec3 sw=scene_color(uv+vec2(-1,1)*pixel);
    vec3 se=scene_color(uv+vec2(1,1)*pixel);
    float lnw=edge_luma(nw),lne=edge_luma(ne),lsw=edge_luma(sw),lse=edge_luma(se),lm=edge_luma(center);
    float low=min(lm,min(min(lnw,lne),min(lsw,lse))),high=max(lm,max(max(lnw,lne),max(lsw,lse)));
    // Retain low-contrast texture detail and avoid extra edge taps on flat areas.
    if (high-low<max(.043,high*.125)) {return center;}
    vec2 dir=vec2(-((lnw+lne)-(lsw+lse)),(lnw+lsw)-(lne+lse));
    float reduce=max((lnw+lne+lsw+lse)*.03125,.0078125);
    // Bound the span without rotating the edge direction at grazing angles.
    dir=dir/max(min(abs(dir.x),abs(dir.y))+reduce,length(dir)*.33)*pixel;
    vec3 a=.5*(scene_color(uv-dir/6.0)+scene_color(uv+dir/6.0));
    vec3 b=a*.5+.25*(scene_color(uv-dir*.5)+scene_color(uv+dir*.5));
    float lb=edge_luma(b);
    // Avoid a discontinuous switch to the full filter on moving thin edges.
    float strength=.6*smoothstep(max(.043,high*.125),max(.09,high*.25),high-low);
    float outside=max(low-lb,lb-high);
    vec3 filtered=mix(center,mix(b,a,smoothstep(0.0,.1*(high-low),outside)),strength);
    // Suppress isolated subpixel highlights where the edge direction is uncertain.
    vec3 neighbors=.25*(nw+ne+sw+se);
    return mix(filtered,neighbors,.18*strength);
}
vec3 reinhard(vec3 hdr) {
    hdr=max(hdr,vec3(0));
    return hdr/(vec3(1)+hdr);
}
@end
@fs post_fs
@include_block post_color
layout(binding=0) uniform post_params {vec4 post_options;}; // Reciprocal size, HDR mapping, FXAA.
in vec2 uv;
out vec4 frag_color;
void main() {
    vec4 center=textureLod(sampler2D(rendered_texture,rendered_sampler),uv,0.0);
    vec3 color=post_options.w > .5 ? fxaa(uv,post_options.xy,center.rgb) : center.rgb;
    if (post_options.z > .5) {color=reinhard(color);}
    frag_color=vec4(color,center.a);
}
@end
@program post present_vs post_fs

@block cinematic_color
@include_block post_color
layout(binding=0) uniform cinematic_params {
    vec4 frame_options;  // inverse width/height, HDR, exposure multiplier
    vec4 mask_options;   // vignette amount, bar height, fade opacity, flare amount
    vec4 lens_options;   // flare threshold, f-stop, focal length (m), blur limit (px)
    vec4 filter_options; // FXAA, SSAO (2 preserves scene alpha), signed vertical span, aspect.
};
in vec2 uv;
out vec4 frag_color;

bool masked() {
    return uv.y < mask_options.y || uv.y > 1.0-mask_options.y || mask_options.z >= 1.0;
}

vec3 ghost(vec2 offset, float spread) {
    vec2 source=.5-offset*spread;
    vec2 edge=min(source,1.0-source);
    float inside=smoothstep(0.0,.06,min(edge.x,edge.y));
    vec3 hdr=scene_color(source);
    float peak=max(hdr.r,max(hdr.g,hdr.b));
    return min(hdr,vec3(16.0))*smoothstep(lens_options.x,lens_options.x+.25,peak)*inside;
}

vec4 compose(vec3 color) {
    if (mask_options.w > 0.0) {
        float opening=clamp(4.0/lens_options.y,.15,2.8);
        vec2 offset=(uv-.5)/sqrt(opening);
        vec3 flare=ghost(offset,1.2)*vec3(.32,.18,.12)
                  +ghost(offset,2.1)*vec3(.12,.20,.28)
                  +ghost(offset,-2.7)*vec3(.14,.20,.12);
        color+=flare*mask_options.w*opening;
    }
    color*=frame_options.w;
    if (frame_options.z > .5) {color=reinhard(color);}
    float vignette=smoothstep(.4,1.35,length(uv*2.0-1.0));
    return vec4(color*(1.0-mask_options.x*vignette)*(1.0-mask_options.z),1);
}
@end

@fs cinematic_fs
@include_block cinematic_color
void main() {
    if (masked()) {frag_color=vec4(0,0,0,1);return;}
    vec3 color=scene_color(uv);
    if (filter_options.x > .5) {color=fxaa(uv,frame_options.xy,color);}
    frag_color=compose(color);
}
@end
@program cinematic present_vs cinematic_fs

@block focus_depth
layout(binding=FOCUS_DEPTH_SLOT) uniform texture2D FOCUS_DEPTH_TEXTURE;
layout(binding=FOCUS_DEPTH_SLOT) uniform sampler FOCUS_DEPTH_SAMPLER;
float read_depth(vec2 uv) {
    return textureLod(sampler2D(FOCUS_DEPTH_TEXTURE,FOCUS_DEPTH_SAMPLER),uv,0.0).r;
}
float linear_depth(float z, vec2 planes) {
    return z >= 1.0 ? planes.y : planes.x/(1.0-z+z*(planes.x/planes.y));
}
@end

@vs cinematic_dof_vs
#define FOCUS_DEPTH_SLOT 2
#define FOCUS_DEPTH_TEXTURE autofocus_depth_texture
#define FOCUS_DEPTH_SAMPLER autofocus_depth_sampler
@include_block focus_depth
layout(binding=1) uniform focus_params {vec4 focus_options;}; // near, far, manual distance, auto
out vec2 uv;
flat out vec3 focus; // near, far, chosen focal distance
void main() {
    vec2 p=vec2((gl_VertexIndex << 1) & 2,gl_VertexIndex & 2);
    gl_Position=vec4(p*2.0-1.0,0.0,1.0);
    uv=vec2(p.x,1.0-p.y);
    focus=focus_options.xyz;
    if (focus_options.w > .5) {
        float z=read_depth(vec2(.5));
        if (z >= 1.0) {
            z=min(min(read_depth(vec2(.48,.5)),read_depth(vec2(.52,.5))),
                  min(read_depth(vec2(.5,.48)),read_depth(vec2(.5,.52))));
        }
        if (z < 1.0) {focus.z=linear_depth(z,focus.xy);}
    }
}
@end

@fs cinematic_dof_fs
#define FOCUS_DEPTH_SLOT 1
#define FOCUS_DEPTH_TEXTURE focus_depth_texture
#define FOCUS_DEPTH_SAMPLER focus_depth_sampler
@include_block cinematic_color
@include_block focus_depth
flat in vec3 focus;
// Opposite horizon slopes cancel on a plane. Limit their reach in view
// space so a distant background never inherits a foreground silhouette.
float scene_z(float depth) {
    return filter_options.z<0.0 ? mix(focus.x,focus.y,depth) : linear_depth(depth,focus.xy);
}
float horizon_pair(vec2 center,vec2 offset,float z,float span,float reach) {
    vec2 edge=min(center,1.0-center);
    if (any(greaterThanEqual(abs(offset),edge))) {return 0.0;}
    vec2 depths=vec2(read_depth(center-offset),read_depth(center+offset));
    vec2 dz=z-vec2(scene_z(depths.x),scene_z(depths.y));
    float distance=length(offset*vec2(filter_options.w,1.0))*span;
    vec2 angle=dz*inversesqrt(max(dz*dz+distance*distance,vec2(1e-16)));
    vec2 fade=1.0-smoothstep(vec2(reach*.38),vec2(reach),abs(dz));
    // Keep the negative slope for a tilted surface even if it falls outside the radius.
    vec2 contribution=min(angle,angle*fade);
    return max(0.0,contribution.x+contribution.y-.085);
}
float contact_visibility(float z) {
    vec2 size=vec2(textureSize(sampler2D(focus_depth_texture,focus_depth_sampler),0));
    vec2 center=(floor(uv*size)+.5)/size;
    float span=filter_options.z<0.0 ? -filter_options.z : filter_options.z*z;
    float reach=.055*span;
    float radius=clamp(floor(size.y*.017+.5),2.0,12.0);
    float occlusion=0.0;
    for (int i=0;i<2;++i) {
        float r=i==0 ? 1.0 : radius;
        float d=max(1.0,floor(r*.7071+.5));
        occlusion+=horizon_pair(center,vec2(r,0)/size,z,span,reach)
                  +horizon_pair(center,vec2(0,r)/size,z,span,reach)
                  +horizon_pair(center,vec2(d,d)/size,z,span,reach)
                  +horizon_pair(center,vec2(d,-d)/size,z,span,reach);
    }
    return 1.0-min(.48,occlusion*.12);
}
void main() {
    if (masked()) {frag_color=vec4(0,0,0,1);return;}
    float raw=read_depth(uv);
    float z=scene_z(raw);
    float f=lens_options.z;
    float subject=max(f*1.01,focus.z);
    // Thin-lens circle-of-confusion radius on a 24 mm-high sensor.
    float coc=(f*f)/(lens_options.y*max(subject-f,.0001)*.048*frame_options.y);
    float radius=min(lens_options.w,coc*abs(1.0-subject/z));
    vec4 center=textureLod(sampler2D(rendered_texture,rendered_sampler),uv,0.0);
    vec3 color=center.rgb;
    if (radius > .5) {
        const vec2 taps[8]=vec2[8](vec2(.80,.0),vec2(.45,.45),vec2(0,.96),vec2(-.54,.54),
            vec2(-.88,0),vec2(-.45,-.45),vec2(0,-.96),vec2(.54,-.54));
        vec3 sum=color;
        float weight_sum=1.0;
        for (int i=0;i<8;i++) {
            vec2 sample_uv=uv+taps[i]*radius*frame_options.xy;
            float sample_z=linear_depth(read_depth(sample_uv),focus.xy);
            // Keep sharp subjects from bleeding into the blurred side of an edge.
            float sample_radius=coc*abs(1.0-subject/sample_z);
            float weight=smoothstep(.2,1.0,sample_radius/radius)
                        *(1.0-smoothstep(.05,.25,abs(sample_z-z)/max(z,sample_z)));
            sum+=scene_color(sample_uv)*weight;
            weight_sum+=weight;
        }
        color=mix(color,sum/weight_sum,smoothstep(.5,1.5,radius));
    } else if (filter_options.x > .5) {
        color=fxaa(uv,frame_options.xy,color);
    }
    if (filter_options.y>.5 && raw<1.0) {
        float contact=contact_visibility(z);
        color*=mix(contact,1.0,smoothstep(.5,4.0,radius));
    }
    frag_color=compose(color);
    if (filter_options.y>1.5) {frag_color.a=center.a;}
}
@end
@program cinematic_dof cinematic_dof_vs cinematic_dof_fs

@fs panorama_fs
layout(binding=0) uniform panorama_params {
    vec4 camera_right;
    vec4 camera_up;
    vec4 camera_forward;
    vec4 panorama_options;
};
layout(binding=0) uniform texture2D panorama_texture;
layout(binding=0) uniform sampler panorama_sampler;
in vec2 uv;
out vec4 frag_color;
void main() {
    vec2 screen = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    vec3 ray = normalize(camera_forward.xyz + screen.x * camera_right.xyz + screen.y * camera_up.xyz);
    float longitude = abs(ray.x) + abs(ray.z) > 1e-6 ? atan(ray.x, -ray.z) : 0.0;
    vec2 spherical = vec2(0.5 + longitude / 6.28318530718 - panorama_options.x,
                          acos(clamp(ray.y, -1.0, 1.0)) / 3.14159265359);
    vec3 color = textureLod(sampler2D(panorama_texture, panorama_sampler), spherical, 0.0).rgb;
    frag_color = vec4(color * panorama_options.y, 1.0);
}
@end
@program panorama present_vs panorama_fs
