@ctype mat4 lv::Mat4
@ctype vec4 lv::detail::ShaderVec4

@block vertex_common
layout(binding=0) uniform mesh_params {
    mat4 view_projection;
    mat4 normal_matrix;
    mat4 model_matrix;
    mat4 shadow_matrix;
};
in vec3 position;
in vec3 normal;
in vec4 color0;
in vec2 texcoord0;
in vec4 tangent;
centroid out vec3 world_normal;
out vec3 world_position;
out vec4 world_tangent;
out vec4 shadow_position;
out vec4 color;
out vec2 uv;
out float bone_weight;
out vec4 terrain_local;
@end
@block skin_common
layout(binding=2) uniform skin_params {
    mat4 joint_matrices[128];
    vec4 skin_options;
};
in uvec4 joint_indices;
in vec4 joint_weights;
@end
@block morph_common
struct morph_delta {vec4 position;vec4 normal;vec4 tangent;};
layout(binding=4) readonly buffer morph_data {morph_delta deltas[];};
layout(binding=3) uniform morph_params {vec4 morph_meta;vec4 morph_weights0;vec4 morph_weights1;};
void apply_morph(inout vec4 p,inout vec3 n,inout vec3 t) {
    vec3 original_n=n,original_t=t;bool morph_active=false;
    for (int i=0;i<8;++i) {if (float(i)<morph_meta.y) {vec4 weights=i<4 ? morph_weights0:morph_weights1;int component=i&3;float w=component==0 ? weights.x:component==1 ? weights.y:component==2 ? weights.z:weights.w;morph_active=morph_active || w!=0.0;int index=i*int(morph_meta.x)+gl_VertexIndex;p.xyz+=deltas[index].position.xyz*w;n+=deltas[index].normal.xyz*w;t+=deltas[index].tangent.xyz*w;}}
    if (morph_active) {n=dot(n,n)>1e-16 ? normalize(n):original_n;t=dot(t,t)>1e-16 ? normalize(t):original_t;}
}
@end
@vs mesh_vs
@include_block vertex_common
void main() {
    vec4 p=vec4(position,1.0);
    vec4 world=model_matrix*p;
    gl_Position=view_projection*world;world_position=world.xyz;
    world_normal=mat3(normal_matrix)*normal;
    world_tangent=vec4(mat3(model_matrix)*tangent.xyz,tangent.w*sign(determinant(mat3(model_matrix))));
    shadow_position=shadow_matrix*world;color=color0;uv=texcoord0;bone_weight=0.0;
    terrain_local=vec4(normal,position.y);
}
@end
@vs skin_vs
@include_block vertex_common
@include_block skin_common
void main() {
    vec4 p=vec4(position,1.0);vec3 n=normal;vec3 t=tangent.xyz;float handed=tangent.w;
    if (skin_options.x > 0.5) {
        mat4 skin=joint_weights.x*joint_matrices[joint_indices.x]+joint_weights.y*joint_matrices[joint_indices.y]+joint_weights.z*joint_matrices[joint_indices.z]+joint_weights.w*joint_matrices[joint_indices.w];
        p=skin*p;mat3 linear=mat3(skin);
        vec3 a=cross(linear[1],linear[2]);vec3 b=cross(linear[2],linear[0]);vec3 c=cross(linear[0],linear[1]);float d=dot(linear[0],a);
        n=abs(d) > 0.00000001 ? (mat3(a,b,c)*normal)/d:linear*normal;
        if (dot(n,n) < 0.00000001) {n=normal;}t=linear*t;handed*=sign(d);
    }
    vec4 world=model_matrix*p;gl_Position=view_projection*world;world_position=world.xyz;world_normal=mat3(normal_matrix)*n;
    world_tangent=vec4(mat3(model_matrix)*t,handed*sign(determinant(mat3(model_matrix))));
    shadow_position=shadow_matrix*world;color=color0;uv=texcoord0;
    bone_weight=skin_options.y < 0.0 ? max(max(joint_weights.x,joint_weights.y),max(joint_weights.z,joint_weights.w)):dot(joint_weights,vec4(equal(joint_indices,uvec4(uint(skin_options.y)))));
    if (skin_options.x < .5) {bone_weight=0.0;}
    terrain_local=vec4(n,p.y);
}
@end
@vs morph_mesh_vs
@include_block vertex_common
@include_block morph_common
void main() {
    vec4 p=vec4(position,1.0);vec3 n=normal,t=tangent.xyz;apply_morph(p,n,t);
    vec4 world=model_matrix*p;
    gl_Position=view_projection*world;world_position=world.xyz;
    world_normal=mat3(normal_matrix)*n;
    world_tangent=vec4(mat3(model_matrix)*t,tangent.w*sign(determinant(mat3(model_matrix))));
    shadow_position=shadow_matrix*world;color=color0;uv=texcoord0;bone_weight=0.0;
    terrain_local=vec4(n,p.y);
}
@end
@vs morph_skin_vs
@include_block vertex_common
@include_block skin_common
@include_block morph_common
void main() {
    vec4 p=vec4(position,1.0);vec3 n=normal;vec3 t=tangent.xyz;float handed=tangent.w;apply_morph(p,n,t);
    if (skin_options.x > 0.5) {
        mat4 skin=joint_weights.x*joint_matrices[joint_indices.x]+joint_weights.y*joint_matrices[joint_indices.y]+joint_weights.z*joint_matrices[joint_indices.z]+joint_weights.w*joint_matrices[joint_indices.w];
        p=skin*p;mat3 linear=mat3(skin);
        vec3 a=cross(linear[1],linear[2]);vec3 b=cross(linear[2],linear[0]);vec3 c=cross(linear[0],linear[1]);float d=dot(linear[0],a);
        n=abs(d) > 0.00000001 ? (mat3(a,b,c)*n)/d:linear*n;
        if (dot(n,n) < 0.00000001) {n=normal;}t=linear*t;handed*=sign(d);
    }
    vec4 world=model_matrix*p;gl_Position=view_projection*world;world_position=world.xyz;world_normal=mat3(normal_matrix)*n;
    world_tangent=vec4(mat3(model_matrix)*t,handed*sign(determinant(mat3(model_matrix))));
    shadow_position=shadow_matrix*world;color=color0;uv=texcoord0;
    bone_weight=skin_options.y < 0.0 ? max(max(joint_weights.x,joint_weights.y),max(joint_weights.z,joint_weights.w)):dot(joint_weights,vec4(equal(joint_indices,uvec4(uint(skin_options.y)))));
    if (skin_options.x < .5) {bone_weight=0.0;}
    terrain_local=vec4(n,p.y);
}
@end
@vs instance_vs
@include_block vertex_common
in vec4 instance0;
in vec4 instance1;
in vec4 instance2;
in vec4 instance3;
void main() {
    mat4 m=mat4(instance0,instance1,instance2,instance3);mat3 linear=mat3(m);
    vec3 a=cross(linear[1],linear[2]),b=cross(linear[2],linear[0]),c=cross(linear[0],linear[1]);float d=dot(linear[0],a);
    vec4 p=m*vec4(position,1);gl_Position=view_projection*p;world_position=p.xyz;
    world_normal=(mat3(a,b,c)*normal)/d;world_tangent=vec4(linear*tangent.xyz,tangent.w*sign(d));
    shadow_position=shadow_matrix*p;color=color0;uv=texcoord0;bone_weight=0.0;
    terrain_local=vec4(normal,position.y);
}
@end
@block mesh_fragment
#if MINVEX_EXTENDED_LIGHTING
layout(binding=1) uniform material_params {
#else
layout(binding=1) uniform basic_material_params {
#endif
    vec4 base_color;
    vec4 light_direction;
    vec4 light_color;
    vec4 options;
    vec4 normal_options;
    vec4 shadow_options;
    vec4 shadow_geometry; // depth range, inverse world width/height, tan(source angle / 2)
    vec4 pcss_options; // blocker samples, filter samples, max radius in texels
    vec4 debug_options;
    vec4 pbr_options;
    vec4 eye_position;
    vec4 view_direction;
    vec4 local_positions[8];
    vec4 local_colors[8];
    vec4 local_directions[8];
    vec4 local_cones[8];
    vec4 ambient_color;
    vec4 emissive_color; // Linear radiance and texture presence.
    vec4 occlusion_options; // Strength for a separate map, strength for packed ORM.
    vec4 environment_options; // Inverse rotation cosine/sine, intensity, reflection encoding scale.
    vec4 environment_diffuse[9]; // Coefficients in RGB, last reflection mip in [0].w.
    vec4 section_plane; // World-space normal and offset. Zero disables clipping.
    vec4 terrain_scale_x;
    vec4 terrain_scale_z;
    vec4 terrain_roughness;
    vec4 terrain_projection; // Inverse metres per tile, including the B layer's side projections.
    vec4 terrain_normal_strength;
    vec4 terrain_variation;
    vec4 cloud_shadow_layer; // Coverage, density, base height and thickness in km.
    vec4 cloud_shadow_field; // X/Z wind offset in km, feature scale in km, shadow strength.
    vec4 cloud_shadow_options; // Ground Y in km and single-layer shadow flag.
    vec4 reflection_clip; // Water Y and clipping enable for planar captures.
#if MINVEX_EXTENDED_LIGHTING
    vec4 rect_meta;
    vec4 rect_positions[4];
    vec4 rect_right[4];
    vec4 rect_up[4];
    vec4 rect_colors[4];
    vec4 rect_options[4];
    vec4 local_shadow_params[8];
    vec4 local_atlas;
    mat4 local_shadow_matrices[24];
#endif
};
layout(binding=0) uniform texture2D base_texture;
layout(binding=0) uniform sampler base_sampler;
layout(binding=1) uniform texture2D normal_texture;
layout(binding=1) uniform sampler normal_sampler;
layout(binding=2) uniform texture2D shadow_texture;
layout(binding=2) uniform sampler shadow_sampler;
layout(binding=11) uniform texture2D terrain_weights;
layout(binding=12) uniform texture2D terrain_green;
layout(binding=13) uniform texture2D terrain_blue;
layout(binding=14) uniform texture2D terrain_alpha;
layout(binding=15) uniform texture2DArray terrain_normals;
layout(binding=10) uniform sampler terrain_weight_sampler;
#if MINVEX_PBR
layout(binding=3) uniform texture2D metallic_roughness_texture;
layout(binding=3) uniform sampler metallic_roughness_sampler;
layout(binding=8) uniform texture2D emissive_texture;
layout(binding=7) uniform sampler emissive_sampler;
layout(binding=9) uniform texture2D occlusion_texture;
layout(binding=8) uniform sampler occlusion_sampler;
layout(binding=10) uniform texture2D environment_texture;
layout(binding=9) uniform sampler environment_sampler;
#endif
#if MINVEX_EXTENDED_LIGHTING
layout(binding=5) uniform texture2D local_shadow_texture;
layout(binding=4) uniform sampler local_shadow_sampler;
#if MINVEX_PBR
layout(binding=6) uniform texture2D ltc_matrix_texture;
layout(binding=5) uniform sampler ltc_matrix_sampler;
layout(binding=7) uniform texture2D ltc_amplitude_texture;
layout(binding=6) uniform sampler ltc_amplitude_sampler;
#endif
#endif
centroid in vec3 world_normal;
in vec3 world_position;
in vec4 world_tangent;
in vec4 shadow_position;
in vec4 color;
in vec2 uv;
in float bone_weight;
in vec4 terrain_local;
out vec4 frag_color;
@include cloud_field.glsl

float cloud_shadow_density(vec3 p, float eye, vec3 sun, float fraction) {
    float height=cloud_shadow_layer.z+cloud_shadow_layer.w*fraction;
    if (height <= eye) { return 0.0; }
    const float earth=6371.0;
    float offset=(height-eye)*(2.0*earth+height+eye);
    float projection=(earth+eye)*sun.y;
    float distance_to_layer=offset/(sqrt(projection*projection+offset)+projection);
    vec2 q=(p.xz+sun.xz*distance_to_layer+cloud_shadow_field.xy)/cloud_shadow_field.z;
    return cloud_field_density(q,fraction,cloud_shadow_layer.x,cloud_shadow_layer.y,
        mix(.17,.56,smoothstep(5.0,28.0,distance_to_layer)));
}
float cloud_visibility(vec3 position, vec3 sun) {
    if (light_direction.w<=0.0 || cloud_shadow_field.w<=0.0 ||
        cloud_shadow_layer.x<=0.0 || cloud_shadow_layer.y<=0.0 || sun.y<=.022) { return 1.0; }
    vec3 p=position*.001;
    float eye=clamp(p.y-cloud_shadow_options.x,.001,79.9);
    if (eye>=cloud_shadow_layer.z+cloud_shadow_layer.w) { return 1.0; }
    float mid=cloud_shadow_density(p,eye,sun,.46);
    float optical=mid;
    if (cloud_shadow_options.y<.5) {
        optical=.54*mid+.23*(cloud_shadow_density(p,eye,sun,.22)+cloud_shadow_density(p,eye,sun,.74));
    }
    float opacity=1.0-exp(-3.2*optical*cloud_shadow_layer.w/max(.26,sun.y));
    return 1.0-cloud_shadow_field.w*smoothstep(.022,.115,sun.y)*opacity;
}

#if MINVEX_PBR
vec3 environment_direction(vec3 d) {
    float c=environment_options.x,s=environment_options.y;
    return vec3(c*d.x+s*d.z,d.y,c*d.z-s*d.x);
}
vec2 environment_uv(vec3 r) {
    float longitude=abs(r.x)+abs(r.z)>1e-6 ? atan(r.x,-r.z):0.0;
    return vec2(.5+longitude*.159154943,acos(clamp(r.y,-1.0,1.0))*.318309886);
}
vec3 environment_light(vec3 diffuse,vec3 f0,float roughness,vec3 n,vec3 v) {
    vec3 d=environment_direction(n);
    vec3 irradiance=environment_diffuse[0].rgb*.282095
        +.488603*(environment_diffuse[1].rgb*d.x+environment_diffuse[2].rgb*d.y+environment_diffuse[3].rgb*d.z)
        +1.092548*(environment_diffuse[4].rgb*d.x*d.y+environment_diffuse[5].rgb*d.y*d.z+environment_diffuse[7].rgb*d.x*d.z)
        +environment_diffuse[6].rgb*(.315392*(3.0*d.y*d.y-1.0))
        +environment_diffuse[8].rgb*(.546274*(d.x*d.x-d.z*d.z));
    vec3 r=environment_direction(reflect(-v,n));
    float lod=roughness*6.0+(environment_diffuse[0].w-6.0)*min(1.0,roughness*5.0);
    if (environment_diffuse[1].w>.5) { lod=environment_diffuse[0].w*clamp(1.37*roughness-.07,0.0,1.0); }
    vec3 radiance=textureLod(sampler2D(environment_texture,environment_sampler),environment_uv(r),lod).rgb;
    if (environment_diffuse[1].w>1.5) { radiance*=radiance; }
    radiance *= environment_options.w;
    float edge=1.0-clamp(dot(n,v),0.0,1.0),edge2=edge*edge;
    vec3 fresnel=f0+(max(vec3(1.0-roughness),f0)-f0)*(edge2*edge2*edge);
    return environment_options.z*(diffuse*(1.0-fresnel)*max(irradiance,vec3(0))+radiance*fresnel*(1.0-.28*roughness));
}
vec3 environment_ldr(vec3 rgb) {
    float peak=max(max(rgb.r,rgb.g),rgb.b);
    if (peak<=.8) { return rgb; }
    float compressed=1.0-.04/(peak-.6);
    return rgb*(compressed/peak);
}
struct Brdf {
    vec3 diffuse, f0;
    float alphaSquared, nDotV, viewMask;
};
Brdf prepare_brdf(vec3 base,float metallic,float roughness,vec3 n,vec3 v) {
    float a=roughness*roughness,a2=a*a,nv=max(dot(n,v),.00001);
    float gv=2.0*nv/(nv+sqrt(a2+(1.0-a2)*nv*nv));
    return Brdf((1.0-metallic)*base/3.14159265,mix(vec3(.04),base,metallic),a2,nv,gv);
}
vec3 direct_brdf(Brdf brdf,vec3 n,vec3 v,vec3 l) {
    float nl=max(dot(n,l),0.0);
    vec3 hv=v+l;
    float h2=dot(hv,hv);
    if (nl<=0.0 || h2<.0000001) {return vec3(0);}
    vec3 h=hv*inversesqrt(h2);
    float nh=max(dot(n,h),0.0),vh=max(dot(v,h),0.0);
    float a2=brdf.alphaSquared,d=nh*nh*(a2-1.0)+1.0;
    float distribution=a2/(3.14159265*d*d);
    float gl=2.0*nl/(nl+sqrt(a2+(1.0-a2)*nl*nl));
    float fresnel=1.0-vh,squared=fresnel*fresnel;
    vec3 f=brdf.f0+(vec3(1)-brdf.f0)*(squared*squared*fresnel);
    return ((vec3(1)-f)*brdf.diffuse+f*(distribution*brdf.viewMask*gl/max(4.0*brdf.nDotV*nl,.00001)))*nl;
}
#endif
#if MINVEX_EXTENDED_LIGHTING
// Polygon integral and LTC fit: Heitz et al., SIGGRAPH 2016; third_party/ltc/LICENSE.
vec3 ltc_edge(vec3 a,vec3 b) {
    float x=clamp(dot(a,b),-1.0,1.0),y=abs(x);
    float v=(0.8543985+(0.4965155+0.0145206*y)*y)/(3.4175940+(4.1616724+y)*y);
    return cross(a,b)*(x>0.0 ? v:0.5*inversesqrt(max(1.0-x*x,1e-7))-v);
}
float polygon_irradiance(mat3 transform,vec3 points[4]) {
    vec3 a[4];vec3 b[5];int count=0;
    for(int j=0;j<4;++j) {a[j]=transform*(points[j]-world_position);}
    for(int j=0;j<4;++j) {
        vec3 p=a[j],q=a[(j+1)&3];bool inside=p.z>0.0,next=q.z>0.0;
        if(inside&&count<5) {b[count++]=p;}
        if(inside!=next&&count<5) {b[count++]=mix(p,q,p.z/(p.z-q.z));}
    }
    if(count<3) {return 0.0;}
    for(int j=0;j<5;++j) {if(j<count) {b[j]*=inversesqrt(max(dot(b[j],b[j]),1e-16));}}
    vec3 sum=vec3(0);for(int j=0;j<5;++j) {if(j<count) {sum+=ltc_edge(b[j],b[j+1==count ? 0:j+1]);}}
    return clamp(abs(sum.z),0.0,1.0);
}
vec3 rectangle_lighting(vec3 base,float metallic,float roughness,vec3 n,vec3 v,bool pbr) {
    if(rect_meta.x<0.5) {return vec3(0);}
    vec3 t=v-n*dot(v,n);if(dot(t,t)<1e-8) {t=cross(abs(n.y)<.99 ? vec3(0,1,0):vec3(1,0,0),n);}t=normalize(t);
    mat3 basis=transpose(mat3(t,cross(n,t),n));
#if MINVEX_PBR
    vec4 coefficients=vec4(1,0,0,1),amplitude=vec4(1,0,0,0);
    if(pbr) {vec2 coord=vec2(roughness,sqrt(max(0.0,1.0-max(dot(n,v),0.0))))*(63.0/64.0)+vec2(.5/64.0);coefficients=textureLod(sampler2D(ltc_matrix_texture,ltc_matrix_sampler),coord,0.0);amplitude=textureLod(sampler2D(ltc_amplitude_texture,ltc_amplitude_sampler),coord,0.0);}
    mat3 fit=mat3(vec3(coefficients.x,0,coefficients.y),vec3(0,1,0),vec3(coefficients.z,0,coefficients.w))*basis;
#endif
    vec3 result=vec3(0);
    for(int i=0;i<4;++i) {if(float(i)>=rect_meta.x) {break;}
        vec3 center=rect_positions[i].xyz,r=rect_right[i].xyz,u=rect_up[i].xyz,normal=cross(r,u),offset=world_position-center;
        if(rect_options[i].x<.5&&dot(offset,normal)<=0.0) {continue;}
        vec3 nearest=center+r*clamp(dot(offset,r)/max(dot(r,r),1e-12),-1.0,1.0)+u*clamp(dot(offset,u)/max(dot(u,u),1e-12),-1.0,1.0);
        float d=length(world_position-nearest),range=rect_positions[i].w;
        if(d>=range||rect_colors[i].w<=0.0) {continue;}
        // Entire emitter below the receiving plane. Skip both polygon integrals.
        if(dot(offset,n)>=abs(dot(r,n))+abs(dot(u,n))) {continue;}
        vec3 points[4];points[0]=center-r-u;points[1]=center+r-u;points[2]=center+r+u;points[3]=center-r+u;
        float diffuse=polygon_irradiance(basis,points);vec3 value=base*diffuse;
#if MINVEX_PBR
        if(pbr) {vec3 f0=mix(vec3(.04),base,metallic);float specular=polygon_irradiance(fit,points);value=base*(1.0-metallic)*(vec3(1)-f0)*diffuse+(f0*amplitude.x+(vec3(1)-f0)*amplitude.y)*specular;}
#endif
        float fade=max(1.0-d/range,0.0);result+=value*rect_colors[i].rgb*rect_colors[i].w*fade*fade;
    }return result;
}
int cube_face(vec3 v) {vec3 a=abs(v);if(a.x>=a.y&&a.x>=a.z) {return v.x>=0.0 ? 0:1;}if(a.y>=a.z) {return v.y>=0.0 ? 2:3;}return v.z>=0.0 ? 4:5;}
vec3 cube_ray(int face,vec2 uv0) {float x=uv0.x*2.0-1.0,y=1.0-uv0.y*2.0;if(face==0){return vec3(1,y,x);}if(face==1){return vec3(-1,y,-x);}if(face==2){return vec3(-x,1,-y);}if(face==3){return vec3(-x,-1,y);}if(face==4){return vec3(-x,y,1);}return vec3(x,y,-1);}
vec2 cube_coord(int face,vec3 v) {vec2 q;if(face==0){q=vec2(v.z,v.y)/abs(v.x);}else if(face==1){q=vec2(-v.z,v.y)/abs(v.x);}else if(face==2){q=vec2(-v.x,-v.z)/abs(v.y);}else if(face==3){q=vec2(-v.x,v.z)/abs(v.y);}else if(face==4){q=vec2(-v.x,v.y)/abs(v.z);}else{q=vec2(v.x,v.y)/abs(v.z);}return vec2(q.x*.5+.5,.5-q.y*.5);}
float atlas_depth(int tile,vec2 faceCoord) {float row=floor(float(tile)*local_atlas.w+1e-5);vec2 cell=vec2(float(tile)-row*local_atlas.x,row);float edge=local_atlas.z*.5;return textureLod(sampler2D(local_shadow_texture,local_shadow_sampler),(cell+clamp(faceCoord,vec2(edge),vec2(1.0-edge)))/local_atlas.xy,0.0).r;}
float local_visibility(int i,vec3 n,vec3 toLight,float distance) {
    if(local_shadow_params[i].x<.5) {return 1.0;}
    int first=int(local_shadow_params[i].x)-1;bool point=local_cones[i].y<.5;vec3 ray=world_position-local_positions[i].xyz;int face=point ? cube_face(ray):0;
    vec4 p=local_shadow_matrices[first+face]*vec4(world_position,1);vec3 projected=p.xyz/max(p.w,1e-8);vec2 coord=vec2(projected.x*.5+.5,.5-projected.y*.5);
    if(p.w<=0.0||projected.z<0.0||projected.z>1.0||any(lessThan(coord,vec2(0)))||any(greaterThan(coord,vec2(1)))) {return 1.0;}
    float receiver=distance/local_positions[i].w-local_shadow_params[i].z-local_shadow_params[i].w*(1.0-max(dot(n,toLight),0.0));
    if(local_shadow_params[i].y<.5) {return receiver<=atlas_depth(first+face,coord) ? 1.0:0.0;}
    float sum=0.0;
    for(int y=-1;y<=1;++y) {for(int x=-1;x<=1;++x) {vec2 uv0=coord+vec2(float(x),float(y))*local_atlas.z;int nextFace=face;
        if(point) {vec3 direction=cube_ray(face,uv0);nextFace=cube_face(direction);uv0=cube_coord(nextFace,direction);}
        else if(any(lessThan(uv0,vec2(0)))||any(greaterThan(uv0,vec2(1)))) {sum+=1.0;continue;}
        sum+=receiver<=atlas_depth(first+nextFace,uv0) ? 1.0:0.0;
    }}return sum/9.0;
}

#endif

// Fixed progressive disk: deterministic across frames and shared by search/filter.
const vec2 shadow_disk[64]=vec2[64](
    vec2(0.00000000,0.00000000),
    vec2(-0.52139853,0.47764377),
    vec2(0.04371286,-0.49808552),
    vec2(0.52692351,0.68727841),
    vec2(-0.34814879,-0.06158262),
    vec2(0.66704713,-0.42432078),
    vec2(-0.15897452,0.59137729),
    vec2(-0.43113904,-0.83013199),
    vec2(0.23483032,0.08575966),
    vec2(-0.69325917,0.28616731),
    vec2(0.23693711,-0.50632085),
    vec2(0.26977083,0.86007192),
    vec2(-0.37464744,-0.21711585),
    vec2(0.80981677,-0.17803595),
    vec2(-0.38041236,0.54109744),
    vec2(-0.12442994,-0.96021726),
    vec2(0.13517212,0.11392321),
    vec2(-0.72824657,0.03011528),
    vec2(0.37591356,-0.37408420),
    vec2(-0.04082786,0.88294002),
    vec2(-0.25326253,-0.30349315),
    vec2(0.80285798,0.10802341),
    vec2(-0.52319658,0.36402656),
    vec2(0.20894004,-0.92875942),
    vec2(0.15222993,0.26566153),
    vec2(-0.73409909,-0.23419763),
    vec2(0.53223973,-0.24590825),
    vec2(-0.35461975,0.84734576),
    vec2(-0.15829656,-0.44010476),
    vec2(0.75045586,0.39441857),
    vec2(-0.66203911,0.17451138),
    vec2(0.53232008,-0.82788003),
    vec2(0.02117202,0.12319393),
    vec2(-0.56772304,-0.43967664),
    vec2(0.51362850,-0.04255307),
    vec2(-0.59419443,0.64230677),
    vec2(0.00182935,-0.37499554),
    vec2(0.53777052,0.59281351),
    vec2(-0.62233294,-0.05767768),
    vec2(0.75173649,-0.57054119),
    vec2(-0.05002743,0.27499501),
    vec2(-0.40496417,-0.64352857),
    vec2(0.55245079,0.15140386),
    vec2(-0.80962676,0.41548708),
    vec2(0.15666878,-0.42258714),
    vec2(0.31615988,0.77663887),
    vec2(-0.60829196,-0.28828091),
    vec2(0.93294678,-0.28763746),
    vec2(-0.10947045,0.18679192),
    vec2(-0.15526188,-0.72302749),
    vec2(0.44419744,0.31553706),
    vec2(-0.88582567,0.11039875),
    vec2(0.26871687,-0.31569961),
    vec2(0.02987177,0.81913532),
    vec2(-0.45590631,-0.46262775),
    vec2(0.95889060,0.04902872),
    vec2(-0.25495125,0.21065342),
    vec2(0.10786682,-0.77313631),
    vec2(0.33997690,0.49375166),
    vec2(-0.90341756,-0.20787427),
    vec2(0.42121695,-0.23864468),
    vec2(-0.26443876,0.81513627),
    vec2(-0.28882018,-0.63321237),
    vec2(0.91335859,0.38749333));
float shadow_depth(vec2 coord) {
    // Outside the single Sun map is unoccluded; never wrap to an unrelated edge.
    if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) {return 1.0;}
    float edge=shadow_options.y*.5;
    return textureLod(sampler2D(shadow_texture,shadow_sampler),clamp(coord,vec2(edge),vec2(1.0-edge)),0.0).r;
}
float shadow_relative_depth(vec2 coord,vec2 offset,vec2 plane) {
    vec2 sampleCoord=coord+offset;
    if (any(lessThan(sampleCoord,vec2(0))) || any(greaterThan(sampleCoord,vec2(1)))) {return 1.0;}
    float depth=textureLod(sampler2D(shadow_texture,shadow_sampler),sampleCoord,0.0).r;
    return depth-dot(plane,offset);
}
// Blend a quadratic B-spline with a wider box for subpixel shadow edges.
// The comparison still runs on unfiltered depths.
vec3 shadow_weights(float f) {
    vec3 spline=vec3(.5*(.5-f)*(.5-f),.75-f*f,.5*(.5+f)*(.5+f));
    return mix(vec3(1.0/3.0),spline,.68);
}
vec2 shadow_radius(float worldRadius) {
    vec2 radius=worldRadius*shadow_geometry.yz;
    return radius*min(1.0,pcss_options.z*shadow_options.y/max(max(radius.x,radius.y),.00000001));
}
// Visibility, normalized blocker count, receiver-plane-corrected linear depth, normalized radius.
vec4 shadow_result(vec3 n,vec2 plane) {
    if (shadow_options.x < .5) {return vec4(1,0,1,0);}
    vec3 p=shadow_position.xyz/shadow_position.w;vec2 coord=vec2(p.x*.5+.5,.5-p.y*.5);
    if (p.z < 0.0 || p.z > 1.0 || any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) {return vec4(1,0,1,0);}
    float bias=shadow_options.z+shadow_options.w*(1.0-max(dot(n,light_direction.xyz),0.0));
    float receiver=p.z-bias;
    if (shadow_options.x < 1.5 || (shadow_options.x > 2.5 && shadow_geometry.w == 0.0)) {
        float depth=shadow_depth(coord),v=receiver<=depth ? 1.0:0.0;return vec4(v,1.0-v,v>.5 ? 1.0:depth,0);
    }
    if (shadow_options.x < 2.5) {
        vec2 sub=fract(coord/shadow_options.y)-.5;
        vec3 wx=shadow_weights(sub.x),wy=shadow_weights(sub.y);
        float sum=0.0;
        for (int y=-1;y<=1;++y) {for (int x=-1;x<=1;++x) {
            vec2 offset=(vec2(float(x),float(y))-sub)*shadow_options.y;
            float depth=shadow_depth(coord+offset);
            sum+=depth>=1.0 || receiver+dot(plane,offset)<=depth ? wx[x+1]*wy[y+1]:0.0;
        }}
        return vec4(sum,0,1,0);
    }
    // Orthographic raw depth is linear. An angular source grows with separation;
    // perspective PCSS's receiver/blocker division is intentionally absent.
    vec2 search=shadow_radius(p.z*shadow_geometry.x*shadow_geometry.w);
    float count=0.0,total=0.0;
    for (int i=0;i<64;++i) {if (i>=int(pcss_options.x)) {break;}
        vec2 offset=shadow_disk[i]*search;
        float depth=shadow_relative_depth(coord,offset,plane);
        if (depth<receiver) {count+=1.0;total+=depth;}
    }
    if (count==0.0) {return vec4(1,0,1,0);}
    float average=total/count;
    vec2 radius=shadow_radius(max(p.z-average,0.0)*shadow_geometry.x*shadow_geometry.w);
    float sum=0.0;
    for (int i=0;i<64;++i) {if (i>=int(pcss_options.y)) {break;}
        vec2 offset=shadow_disk[i]*radius;
        sum+=receiver<=shadow_relative_depth(coord,offset,plane) ? 1.0:0.0;
    }
    return vec4(sum/pcss_options.y,count/pcss_options.x,average,max(radius.x,radius.y)/(shadow_options.y*pcss_options.z));
}
float local_attenuation(int i,out vec3 direction,out float distance) {
    vec3 delta=local_positions[i].xyz-world_position;
    float distanceSquared=dot(delta,delta);
    distance=sqrt(distanceSquared);
    direction=delta/max(distance,.00001);
    float fade=1.0-distance/max(local_positions[i].w,.00001);
    if (fade<=0.0) {return 0.0;}
    float attenuation=fade*fade/(1.0+distanceSquared);
    if (local_cones[i].y>.5) {
        float cone=dot(-direction,local_directions[i].xyz);
        attenuation*=clamp((cone-local_directions[i].w)/max(local_cones[i].x-local_directions[i].w,.00001),0.0,1.0);
    }
    return attenuation;
}
vec3 terrain_albedo(int layer,vec2 p,vec2 dx,vec2 dy) {
    if (layer==0) {return textureGrad(sampler2D(base_texture,base_sampler),p,dx,dy).rgb;}
    if (layer==1) {return textureGrad(sampler2D(terrain_green,base_sampler),p,dx,dy).rgb;}
    if (layer==2) {return textureGrad(sampler2D(terrain_blue,base_sampler),p,dx,dy).rgb;}
    return textureGrad(sampler2D(terrain_alpha,base_sampler),p,dx,dy).rgb;
}
vec2 terrain_slope(int layer,vec2 p,vec2 dx,vec2 dy) {
    vec3 normal=textureGrad(sampler2DArray(terrain_normals,base_sampler),vec3(p,float(layer)),dx,dy).xyz*2.0-1.0;
    // An 8-bit flat map encodes X and Y as 128.
    return (normal.xy-vec2(1.0/255.0))/max(.25,normal.z);
}
vec3 terrain_random(vec2 node,int layer) {
    vec3 ripple=fract(vec3(node.x,node.y,node.x+node.y+float(layer)*19.0)*vec3(.1031,.1030,.0973));
    ripple+=dot(ripple,ripple.yzx+19.19);
    return fract((ripple.xxy+ripple.yzz)*ripple.zyx);
}
vec3 terrain_layer(int layer,vec2 p,vec2 dx,vec2 dy,float strength,float variation,out vec2 slope) {
    slope=vec2(0);
    if (variation<=0.0) {
        if (strength>0.0) {slope=terrain_slope(layer,p,dx,dy)*strength;}
        return terrain_albedo(layer,p,dx,dy);
    }
    // A triangle's samples depend only on its shared vertices. A crossing sample's weight tends to zero at the edge.
    vec2 grid=vec2(p.x-p.y*.57735027,p.y*1.15470054)/2.2;
    vec2 f=fract(grid);
    vec2 corner=floor(grid);
    float flip=step(1.0,f.x+f.y);
    vec3 weights=mix(vec3(1.0-f.x-f.y,f.x,f.y),vec3(f.x+f.y-1.0,1.0-f.y,1.0-f.x),flip);
    weights*=weights;
    weights/=dot(weights,vec3(1.0));
    vec2 nodes[3]=vec2[3](corner+vec2(flip),corner+vec2(1,0),corner+vec2(0,1));
    vec3 result=vec3(0);
    for (int i=0;i<3;++i) {
        vec3 random=terrain_random(nodes[i],layer);
        float angle=(random.z-.5)*6.28318531*variation;
        float c=cos(angle),s=sin(angle);
        mat2 rotation=mat2(c,s,-s,c);
        float scale=1.0+(random.y-.5)*.32*variation;
        vec2 shifted=rotation*p*scale+(random.xy-.5)*variation;
        // Stable gradients prevent distant tiling boundaries from choosing different mip levels.
        vec2 gx=rotation*dx*scale,gy=rotation*dy*scale;
        vec3 tint=vec3(1.0)+variation*(random.x-.5)*vec3(.23,.16,.21);
        result+=terrain_albedo(layer,shifted,gx,gy)*tint*weights[i];
        if (strength>0.0) {
            slope+=transpose(rotation)*terrain_slope(layer,shifted,gx,gy)*(weights[i]*strength*scale);
        }
    }
    return result;
}
void terrain_project(int layer,vec2 p,vec2 dx,vec2 dy,float weight,float strength,float variation,float inverseMeters,vec3 gradX,vec3 gradY,
                     inout vec3 surface,inout vec3 relief) {
    if (weight<=.000001) {return;}
    vec2 slope;
    surface+=weight*terrain_layer(layer,p,dx,dy,strength,variation,slope);
    if (strength>0.0) {
        relief+=weight*(gradX*dot(slope,dx)+gradY*dot(slope,dy))/inverseMeters;
    }
}
void main() {
    vec4 albedo=base_color*color;
    vec3 geometric=normalize(world_normal),n=geometric;
#if MINVEX_PBR
    // Estimate normal variance before alpha testing or divergent material paths.
    vec3 nx=dFdx(geometric),ny=dFdy(geometric);
    float normal_variance=min((dot(nx,nx)+dot(ny,ny))/12.0,.008);
#endif
    vec3 terrainRelief=vec3(0);
    bool shadowDebug=debug_options.x>9.5 && debug_options.x<13.5;
    bool shadingNormalDebug=debug_options.x>13.5;
    float surfaceRoughness=1.0;
    if (normal_options.w>.5) {
        vec4 weights=texture(sampler2D(terrain_weights,terrain_weight_sampler),uv);
        float sum=dot(weights,vec4(1.0));
        weights=sum>.00001 ? weights/sum : vec4(1,0,0,0);
        vec2 uvDx=dFdx(uv),uvDy=dFdy(uv);
        vec4 u=uv.x*terrain_scale_x,v=uv.y*terrain_scale_z;
        vec4 ux=uvDx.x*terrain_scale_x,vx=uvDx.y*terrain_scale_z;
        vec4 uy=uvDy.x*terrain_scale_x,vy=uvDy.y*terrain_scale_z;
        vec4 strength=(options.y<.5 || shadowDebug) ? terrain_normal_strength : vec4(0);
        vec3 gradX=vec3(0),gradY=vec3(0);
        if (dot(strength,vec4(1))>0.0) {
            vec3 px=dFdx(world_position),py=dFdy(world_position);
            gradX=cross(py,geometric);
            gradY=cross(geometric,px);
            float determinant=dot(px,gradX);
            float inverse=abs(determinant)>1e-12 ? 1.0/determinant : 0.0;
            gradX*=inverse;
            gradY*=inverse;
        }
        vec3 surface=vec3(0);
        terrain_project(0,vec2(u.r,v.r),vec2(ux.r,vx.r),vec2(uy.r,vy.r),weights.r,strength.r,terrain_variation.r,terrain_projection.r,gradX,gradY,surface,terrainRelief);
        terrain_project(1,vec2(u.g,v.g),vec2(ux.g,vx.g),vec2(uy.g,vy.g),weights.g,strength.g,terrain_variation.g,terrain_projection.g,gradX,gradY,surface,terrainRelief);
        // The three projections contribute their surface gradients through the same weights as color.
        vec3 axes=abs(terrain_local.xyz);
        axes*=axes;
        axes*=axes;
        axes/=max(dot(axes,vec3(1.0)),.00001);
        float height=terrain_local.w*terrain_projection.b;
        float hx=dFdx(height),hy=dFdy(height);
        terrain_project(2,vec2(u.b,v.b),vec2(ux.b,vx.b),vec2(uy.b,vy.b),weights.b*axes.y,strength.b,terrain_variation.b,terrain_projection.b,gradX,gradY,surface,terrainRelief);
        terrain_project(2,vec2(v.b,height),vec2(vx.b,hx),vec2(vy.b,hy),weights.b*axes.x,strength.b,terrain_variation.b,terrain_projection.b,gradX,gradY,surface,terrainRelief);
        terrain_project(2,vec2(u.b,height),vec2(ux.b,hx),vec2(uy.b,hy),weights.b*axes.z,strength.b,terrain_variation.b,terrain_projection.b,gradX,gradY,surface,terrainRelief);
        terrain_project(3,vec2(u.a,v.a),vec2(ux.a,vx.a),vec2(uy.a,vy.a),weights.a,strength.a,terrain_variation.a,terrain_projection.a,gradX,gradY,surface,terrainRelief);
        albedo.rgb*=surface;
        surfaceRoughness=dot(weights,terrain_roughness);
    } else {
        albedo*=texture(sampler2D(base_texture,base_sampler),uv);
    }
    bool needsNormal=normal_options.y>.5 && (options.y<.5 || shadowDebug);
    // Draw-uniform guards keep derivatives valid before alpha discard.
    bool needsUvGrad=needsNormal;
#if MINVEX_PBR
    needsUvGrad=needsUvGrad || (pbr_options.z>.5 &&
        (pbr_options.w>.5 || emissive_color.w>.5 || occlusion_options.x>0.0));
#endif
    vec2 duv1=vec2(0),duv2=vec2(0);
    if (needsUvGrad) {duv1=dFdx(uv);duv2=dFdy(uv);}
    vec3 dp1=vec3(0),dp2=vec3(0);
    if (needsNormal) {dp1=dFdx(world_position);dp2=dFdy(world_position);}
    vec2 shadow_plane=vec2(0);
    bool needsSunShadow=shadowDebug || (options.y<.5 && light_direction.w>0.0);
    if (needsSunShadow && shadow_options.x>1.5 && (shadow_options.x<2.5 || shadow_geometry.w!=0.0)) {
        vec3 projected=shadow_position.xyz/shadow_position.w;
        vec3 sx=dFdx(projected),sy=dFdy(projected);
        vec2 ux=vec2(sx.x*.5,-sx.y*.5),uy=vec2(sy.x*.5,-sy.y*.5);
        float determinant=ux.x*uy.y-ux.y*uy.x;
        // Receiver-plane correction avoids classifying a tilted receiver as its own blocker.
        if (abs(determinant)>.0000000001) {
            shadow_plane=vec2(sx.z*uy.y-sy.z*ux.y,ux.x*sy.z-uy.x*sx.z)/determinant;
        }
    }
    if (options.x >= 0.0 && albedo.a < options.x) {discard;}
    if (dot(section_plane.xyz,world_position)<section_plane.w ||
        (reflection_clip.y>.5 && world_position.y<reflection_clip.x)) {discard;}
    float alpha = normal_options.z > .5 ? clamp(albedo.a, 0.0, 1.0) : 1.0;
    if (debug_options.x > .5 && debug_options.x < 1.5) {frag_color=vec4(albedo.rgb,alpha);return;}
    if (debug_options.x > 1.5 && debug_options.x < 2.5) {frag_color=vec4(1);return;}
    if (debug_options.x > 2.5 && debug_options.x < 3.5) {frag_color=vec4(geometric*.5+.5,1);return;}
    if (debug_options.x > 3.5 && debug_options.x < 4.5) {frag_color=vec4(fract(uv),0,1);return;}
    if (debug_options.x > 4.5 && debug_options.x < 5.5) {float depth=debug_options.w > .5 ? (debug_options.y+gl_FragCoord.z*(debug_options.z-debug_options.y))/debug_options.z:debug_options.y/(debug_options.z-gl_FragCoord.z*(debug_options.z-debug_options.y));frag_color=vec4(vec3(depth),1);return;}
    if (debug_options.x > 6.5 && debug_options.x < 7.5) {float w=clamp(bone_weight,0.0,1.0);frag_color=vec4(w,1.0-abs(w*2.0-1.0),1.0-w,1);return;}
    if (options.y>.5 && !shadowDebug && !shadingNormalDebug) {frag_color=vec4(clamp(albedo.rgb,vec3(0),vec3(65000)),alpha);return;}
    if (needsNormal) {
        vec3 t;vec3 b;
        if (abs(world_tangent.w) > .5) {
            t=world_tangent.xyz-geometric*dot(geometric,world_tangent.xyz);
            t=dot(t,t) > 0.00000001 ? normalize(t):normalize(cross(abs(geometric.y)<.99 ? vec3(0,1,0):vec3(1,0,0),geometric));
            b=cross(geometric,t)*world_tangent.w;
        } else {
            vec3 p2=cross(dp2,geometric),p1=cross(geometric,dp1);t=p2*duv1.x+p1*duv2.x;b=p2*duv1.y+p1*duv2.y;
            float scale=inversesqrt(max(max(dot(t,t),dot(b,b)),0.00000001));t*=scale;b*=scale;
        }
        vec3 mapped=textureGrad(sampler2D(normal_texture,normal_sampler),uv,duv1,duv2).xyz*2.0-1.0;mapped.xy*=normal_options.x;
        vec3 transformed=t*mapped.x+b*mapped.y+geometric*mapped.z;
        if (dot(transformed,transformed) > 0.00000001) {n=normalize(transformed);}
    }
    vec3 detailed=n+terrainRelief;
    if (dot(detailed,detailed)>1e-8) {n=normalize(detailed);}
    n*=gl_FrontFacing ? 1.0:-1.0;
    if (shadingNormalDebug) {frag_color=vec4(n*.5+.5,1);return;}
    bool frontLit=needsSunShadow && dot(n,light_direction.xyz)>0.0;
    vec4 shadow=(frontLit || shadowDebug) ? shadow_result(n,shadow_plane) : vec4(1,0,1,0);
    if (shadowDebug) {
        float value=debug_options.x<10.5 ? shadow.y:debug_options.x<11.5 ? shadow.z:debug_options.x<12.5 ? shadow.w:shadow.x;
        frag_color=vec4(vec3(value),1);return;
    }
    if (frontLit && shadow.x>0.0) {shadow.x*=cloud_visibility(world_position,light_direction.xyz);}
    vec3 direct_albedo=albedo.rgb;
    vec3 indirect=albedo.rgb*ambient_color.rgb;
#if MINVEX_PBR
    if (pbr_options.z>.5) {
        vec3 orm=vec3(1);
        if (pbr_options.w>.5) {
            orm=textureGrad(sampler2D(metallic_roughness_texture,metallic_roughness_sampler),uv,duv1,duv2).rgb;
        }
        float metallic=clamp(pbr_options.x*orm.b,0.0,1.0),roughness=clamp((pbr_options.y*orm.g)*surfaceRoughness,.045,1.0);
        // GGX alpha is roughness squared. Limit broadening to glossy metals.
        float alpha2=roughness*roughness;
        roughness=sqrt(sqrt(alpha2*alpha2+metallic*normal_variance*(1.0-smoothstep(.25,.55,roughness))));
        vec3 eye=debug_options.w>.5 ? view_direction.xyz:eye_position.xyz-world_position;
        vec3 v=dot(eye,eye)>.0000001 ? normalize(eye):n;
        vec3 diffuse=albedo.rgb*(1.0-metallic);
        bool environment=environment_options.z>0.0;
        vec3 result=diffuse*ambient_color.rgb;
        if (environment) { result+=environment_light(diffuse,mix(vec3(.04),albedo.rgb,metallic),roughness,n,v); }
        if (environment || (metallic<1.0 && any(greaterThan(ambient_color.rgb,vec3(0))))) {
            if (occlusion_options.y>0.0) {
                result*=mix(1.0,orm.r,occlusion_options.y);
            } else if (occlusion_options.x>0.0) {
                float ao=textureGrad(sampler2D(occlusion_texture,occlusion_sampler),uv,duv1,duv2).r;
                result*=mix(1.0,ao,occlusion_options.x);
            }
        }
        vec3 emission=emissive_color.rgb;
        if (emissive_color.w>.5) {
            emission*=textureGrad(sampler2D(emissive_texture,emissive_sampler),uv,duv1,duv2).rgb;
        }
        result+=emission;
        if (pbr_options.z>1.5) {
            // Reuse the Basic direct-light path below for environment-only materials.
            direct_albedo=diffuse;
            indirect=result;
        } else {
            Brdf brdf=prepare_brdf(albedo.rgb,metallic,roughness,n,v);
            if (frontLit && shadow.x>0.0) {
                result+=direct_brdf(brdf,n,v,light_direction.xyz)*light_color.rgb*light_direction.w*shadow.x;
            }
            for (int i=0;i<8;++i) {
                if (i>=int(options.z)) {break;}
                if (local_colors[i].w<=0.0) {continue;}
                vec3 direction;
                float distance;
                float attenuation=local_attenuation(i,direction,distance);
                if (attenuation<=0.0 || dot(n,direction)<=0.0) {continue;}
#if MINVEX_EXTENDED_LIGHTING
                attenuation*=local_visibility(i,n,direction,distance);
                if (attenuation<=0.0) {continue;}
#endif
                result+=direct_brdf(brdf,n,v,direction)*local_colors[i].rgb*local_colors[i].w*attenuation;
            }
#if MINVEX_EXTENDED_LIGHTING
            result+=rectangle_lighting(albedo.rgb,metallic,roughness,n,v,true);
#endif
            if (environment && ambient_color.w>.5) { result=environment_ldr(result); }
            frag_color=vec4(clamp(result,vec3(0),vec3(65000)),alpha);
            return;
        }
    }
#endif
    float diffuse=max(dot(n,light_direction.xyz),0.0);
    vec3 illumination=light_color.rgb*diffuse*light_direction.w*shadow.x;
    if (options.w>.5) {
        for (int i=0;i<8;++i) {
            if (i>=int(options.z)) {break;}
            if (local_colors[i].w<=0.0) {continue;}
            vec3 direction;
            float distance;
            float attenuation=local_attenuation(i,direction,distance);
            float nl=dot(n,direction);
            if (attenuation<=0.0 || nl<=0.0) {continue;}
#if MINVEX_EXTENDED_LIGHTING
            attenuation*=local_visibility(i,n,direction,distance);
#endif
            illumination+=local_colors[i].rgb*local_colors[i].w*nl*attenuation;
        }
#if MINVEX_EXTENDED_LIGHTING
        illumination+=rectangle_lighting(vec3(1),0.0,1.0,n,n,false);
#endif
    }
    vec3 rgb=indirect+direct_albedo*illumination;
#if MINVEX_PBR
    if (pbr_options.z>1.5 && ambient_color.w>.5) { rgb=environment_ldr(rgb); }
#endif
    frag_color=vec4(clamp(rgb,vec3(0),vec3(65000)),alpha);
}
@end
@fs mesh_fs
#define MINVEX_EXTENDED_LIGHTING 0
#define MINVEX_PBR 1
@include_block mesh_fragment
@end
@fs mesh_lighting_fs
#define MINVEX_EXTENDED_LIGHTING 1
#define MINVEX_PBR 1
@include_block mesh_fragment
@end
@fs mesh_simple_fs
#define MINVEX_EXTENDED_LIGHTING 0
#define MINVEX_PBR 0
@include_block mesh_fragment
@end
@fs mesh_simple_lighting_fs
#define MINVEX_EXTENDED_LIGHTING 1
#define MINVEX_PBR 0
@include_block mesh_fragment
@end
@program mesh mesh_vs mesh_fs
@program skin skin_vs mesh_fs
@program morph_mesh morph_mesh_vs mesh_fs
@program morph_skin morph_skin_vs mesh_fs
@program mesh_instances instance_vs mesh_fs
@program lit_mesh mesh_vs mesh_lighting_fs
@program lit_skin skin_vs mesh_lighting_fs
@program lit_morph_mesh morph_mesh_vs mesh_lighting_fs
@program lit_morph_skin morph_skin_vs mesh_lighting_fs
@program lit_mesh_instances instance_vs mesh_lighting_fs
@program simple_mesh mesh_vs mesh_simple_fs
@program simple_skin skin_vs mesh_simple_fs
@program simple_morph_mesh morph_mesh_vs mesh_simple_fs
@program simple_morph_skin morph_skin_vs mesh_simple_fs
@program simple_mesh_instances instance_vs mesh_simple_fs
@program lit_simple_mesh mesh_vs mesh_simple_lighting_fs
@program lit_simple_skin skin_vs mesh_simple_lighting_fs
@program lit_simple_morph_mesh morph_mesh_vs mesh_simple_lighting_fs
@program lit_simple_morph_skin morph_skin_vs mesh_simple_lighting_fs
@program lit_simple_mesh_instances instance_vs mesh_simple_lighting_fs

@vs shadow_vs
layout(binding=0) uniform shadow_params {mat4 light_view_projection;mat4 shadow_world;};
in vec3 position;in vec4 color0;in vec2 texcoord0;
out vec2 shadow_uv;out float shadow_alpha;out vec3 shadow_world_position;
void main() {vec4 world=shadow_world*vec4(position,1.0);gl_Position=light_view_projection*world;shadow_world_position=world.xyz;shadow_uv=texcoord0;shadow_alpha=color0.a;}
@end
@vs shadow_skin_vs
layout(binding=0) uniform shadow_params {mat4 light_view_projection;mat4 shadow_world;};
@include_block skin_common
in vec3 position;in vec4 color0;in vec2 texcoord0;
out vec2 shadow_uv;out float shadow_alpha;out vec3 shadow_world_position;
void main() {
    vec4 p=vec4(position,1.0);if (skin_options.x > .5) {p=(joint_weights.x*joint_matrices[joint_indices.x]+joint_weights.y*joint_matrices[joint_indices.y]+joint_weights.z*joint_matrices[joint_indices.z]+joint_weights.w*joint_matrices[joint_indices.w])*p;}
    vec4 world=shadow_world*p;gl_Position=light_view_projection*world;shadow_world_position=world.xyz;shadow_uv=texcoord0;shadow_alpha=color0.a;
}
@end
@vs shadow_instance_vs
layout(binding=0) uniform shadow_params {mat4 light_view_projection;mat4 shadow_world;};
in vec3 position;in vec4 color0;in vec2 texcoord0;
in vec4 instance0;in vec4 instance1;in vec4 instance2;in vec4 instance3;
out vec2 shadow_uv;out float shadow_alpha;out vec3 shadow_world_position;
void main() {vec4 p=mat4(instance0,instance1,instance2,instance3)*vec4(position,1);gl_Position=light_view_projection*p;shadow_world_position=p.xyz;shadow_uv=texcoord0;shadow_alpha=color0.a;}
@end
@fs shadow_fs
layout(binding=1) uniform shadow_material {
    vec4 shadow_mask;
    vec4 shadow_origin_range;
    vec4 section_plane;
};
layout(binding=0) uniform texture2D mask_texture;
layout(binding=0) uniform sampler mask_sampler;
in vec2 shadow_uv;in float shadow_alpha;in vec3 shadow_world_position;
out vec4 shadow_depth;
void main() {
    if (shadow_mask.x >= 0.0 && texture(sampler2D(mask_texture,mask_sampler),shadow_uv).a*shadow_alpha*shadow_mask.y < shadow_mask.x) {discard;}
    if (dot(section_plane.xyz,shadow_world_position)<section_plane.w) {discard;}
    shadow_depth=vec4(shadow_origin_range.w>0.0 ? length(shadow_world_position-shadow_origin_range.xyz)/shadow_origin_range.w:gl_FragCoord.z);
}
@end
@program shadow_mesh shadow_vs shadow_fs
@program shadow_skin shadow_skin_vs shadow_fs
@program shadow_instances shadow_instance_vs shadow_fs

@vs morph_shadow_vs
@include_block morph_common
layout(binding=0) uniform shadow_params {mat4 light_view_projection;mat4 shadow_world;};
in vec3 position;in vec4 color0;in vec2 texcoord0;
out vec2 shadow_uv;out float shadow_alpha;out vec3 shadow_world_position;
void main() {vec4 p=vec4(position,1);vec3 n=vec3(0,0,1),t=vec3(1,0,0);apply_morph(p,n,t);vec4 world=shadow_world*p;gl_Position=light_view_projection*world;shadow_world_position=world.xyz;shadow_uv=texcoord0;shadow_alpha=color0.a;}
@end
@vs morph_shadow_skin_vs
layout(binding=0) uniform shadow_params {mat4 light_view_projection;mat4 shadow_world;};
@include_block skin_common
@include_block morph_common
in vec3 position;in vec4 color0;in vec2 texcoord0;
out vec2 shadow_uv;out float shadow_alpha;out vec3 shadow_world_position;
void main() {
    vec4 p=vec4(position,1.0);vec3 n=vec3(0,0,1),t=vec3(1,0,0);apply_morph(p,n,t);if (skin_options.x > .5) {p=(joint_weights.x*joint_matrices[joint_indices.x]+joint_weights.y*joint_matrices[joint_indices.y]+joint_weights.z*joint_matrices[joint_indices.z]+joint_weights.w*joint_matrices[joint_indices.w])*p;}
    vec4 world=shadow_world*p;gl_Position=light_view_projection*world;shadow_world_position=world.xyz;shadow_uv=texcoord0;shadow_alpha=color0.a;
}
@end
@program morph_shadow_mesh morph_shadow_vs shadow_fs
@program morph_shadow_skin morph_shadow_skin_vs shadow_fs

@vs shadow_clear_vs
void main() {vec2 p=vec2(float((gl_VertexIndex<<1)&2),float(gl_VertexIndex&2));gl_Position=vec4(p*2.0-1.0,1.0,1.0);}
@end
@fs shadow_clear_fs
out vec4 cleared_depth;
void main() {cleared_depth=vec4(1.0);}
@end
@program shadow_clear shadow_clear_vs shadow_clear_fs
