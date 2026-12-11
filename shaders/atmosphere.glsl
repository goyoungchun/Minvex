@ctype vec4 lv::detail::ShaderVec4
@vs atmosphere_vs
out vec2 screen;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    screen = p * 2.0 - 1.0;
    gl_Position = vec4(screen, 0.0, 1.0);
}
@end
@fs atmosphere_fs
@include cloud_field.glsl
layout(binding=0) uniform atmosphere_params {
    vec4 camera_right;
    vec4 camera_up;
    vec4 camera_forward;
    vec4 sun_direction;  // xyz toward the sun, w disc visibility
    vec4 moon_direction; // xyz toward the moon, w angular radius (radians)
    vec4 sky_options;    // altitude (km), aerosol amount, exposure, post processing
    vec4 celestials;     // moon visibility, illuminated fraction, stars, pixel angle
    vec4 cloud_layer;    // coverage, density, base (km), thickness (km)
    vec4 cloud_field;    // world XZ minus wind offset (km), scale (km), march samples
    vec4 sky_pass;       // skybox flag, reflection encoding scale, probe Y sign, reflection pass flag
};
in vec2 screen;
out vec4 frag_color;
const float planet_radius = 6371.0;
const float air_top = 80.0;
const vec3 rayleigh = vec3(.0058, .0135, .0331);

// In a camera-local spherical coordinate system with +Y radial up. Kilometres
// and differences of squared radii retain precision near the ground.
vec2 sphere_range(float eye, float ray_y, float altitude) {
    float b = (planet_radius + eye) * ray_y;
    float d = b*b + (altitude-eye)*(2.0*planet_radius+altitude+eye);
    if (d < 0.0) { return vec2(1.0, -1.0); }
    float root = sqrt(d);
    return vec2(-b-root, -b+root);
}
float altitude_at(float eye, float ray_y, float t) {
    float r = planet_radius + eye;
    float delta = t * (2.0*r*ray_y + t);
    return max(0.0, eye + delta / (sqrt(max(0.0, r*r+delta)) + r));
}
float sun_visibility(float height, float sun_y) {
    float r = planet_radius+height;
    float horizon = -sqrt(height*(2.0*planet_radius+height))/r;
    return smoothstep(horizon-.003, horizon+.003, sun_y);
}
vec2 air_density(float height) {
    return exp(-height / vec2(8.0, 1.2));
}
vec2 sun_depth(float height, float sun_y) {
    const vec2 scale = vec2(8.0, 1.2);
    return air_density(height) * (2.0 * scale) /
        max(vec2(.0001), sun_y + sqrt(sun_y*sun_y + 4.0*scale/planet_radius));
}
vec3 air_light(vec3 ray, float eye, float limit, float mie, out vec3 transmittance) {
    float c = dot(ray, sun_direction.xyz);
    const float g = .76;
    float r_phase = .05968*(1.0+c*c);
    float m_phase = .07958*(1.0-g*g)/pow(1.0+g*g-2.0*g*c, 1.5);
    vec3 integrated = vec3(0.0);
    vec2 view_depth = vec2(0.0);
    float previous = 0.0;
    for (int i = 1; i <= 8; ++i) {
        float u = float(i)/8.0;
        float end = limit*u*u*u;
        float t = (previous+end)*.5;
        float height = altitude_at(eye, ray.y, t);
        vec2 segment = air_density(height)*(end-previous);
        vec3 radial = normalize(vec3(0.0,planet_radius+eye,0.0) + ray*t);
        float sun_y = dot(radial, sun_direction.xyz);
        vec2 optical = view_depth + .5*segment + sun_depth(height,sun_y);
        vec3 incoming = exp(-rayleigh*optical.x - 1.13*mie*optical.y) * sun_visibility(height,sun_y);
        integrated += incoming*(rayleigh*(r_phase*segment.x) + mie*(m_phase*segment.y));
        view_depth += segment;
        previous = end;
    }
    transmittance = exp(-rayleigh*view_depth.x - 1.13*mie*view_depth.y);
    return integrated*20.0;
}

float angular_distance(vec3 a, vec3 b) {
    return length(a-b); // chord length avoids precision loss for small discs
}
vec3 night_stars(vec3 ray, float night) {
    vec3 grid = ray*340.0;
    vec3 cell = floor(grid+.5);
    float distribution = hash31(cell);
    float radius = mix(.17,.36,hash31(cell+19.0));
    float aa = clamp(celestials.w*180.0,.08,.25);
    float star = 1.0-smoothstep(max(0.0,radius-aa),radius+aa,length(grid-cell));
    vec3 tint = mix(vec3(.59,.73,1),vec3(1.0,.85,.69),hash31(cell+41.0));
    return tint * (star*step(.983,distribution)*night*celestials.z) *
        mix(.08,1.4,pow(hash31(cell+3.0),5.0)) * smoothstep(.0,.15,ray.y);
}
vec3 moon_light(vec3 ray, float night, vec3 transmittance) {
    float radius = moon_direction.w;
    float d = angular_distance(ray, moon_direction.xyz);
    float aa = celestials.w*.65;
    if (celestials.x < .5 || d >= radius+aa) { return vec3(0.0); }
    float disc = 1.0-smoothstep(max(0.0,radius-aa),radius+aa,d);
    vec3 axis = abs(moon_direction.y) > .98 ? vec3(0,0,1) : vec3(0,1,0);
    vec3 right = normalize(cross(axis, moon_direction.xyz));
    vec3 up = cross(moon_direction.xyz, right);
    vec2 q = vec2(dot(ray,right),dot(ray,up))/radius;
    float z = sqrt(max(0.0,1.0-dot(q,q)));
    float phase = celestials.y*2.0-1.0;
    float light = smoothstep(-.06,.10,sqrt(max(0.0,1.0-phase*phase))*q.x+phase*z);
    float maria = .54+.36*noise3(vec3(q*3.2,z*2.8))+.17*noise3(vec3(q*13.7,3.0));
    return vec3(.81,.88,1) * transmittance * (disc*(.025*night + light*maria*mix(.38,2.45,night)));
}

float cloud_density(vec3 p, float height, float footprint) {
    float h = (height-cloud_layer.z)/cloud_layer.w;
    return cloud_field_density((p.xz+cloud_field.xy)/cloud_field.z,h,cloud_layer.x,cloud_layer.y,footprint);
}
void march_clouds(vec2 interval, vec3 ray, float eye, float night, vec3 horizon_light,
                  inout vec3 color, inout float transmittance) {
    const float max_distance = 62.0;
    if (interval.y <= interval.x || interval.x >= max_distance || transmittance < .015) { return; }
    float count = cloud_field.w;
    float length_km = min(interval.y,max_distance)-interval.x;
    // Bias step spacing toward the observer on long near-horizontal rays.
    float power = mix(1.0,2.2,smoothstep(6.0,24.0,length_km));
    float previous = interval.x;
    vec3 sunlight = mix(vec3(1.38,.51,.21),vec3(1.32,1.25,1.16),smoothstep(-.028,.42,sun_direction.y));
    float facing = pow(max(0.0,dot(ray,sun_direction.xyz)),12.0);
    float moonward = max(0.0,dot(ray,moon_direction.xyz));
    float moon_fill = celestials.x * celestials.y * smoothstep(-.04,.17,moon_direction.y) * pow(moonward,10.0);
    float jitter = sky_pass.w > .5 ? .5 : fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
    for (int i = 1; i <= 56; ++i) {
        if (float(i) > count || transmittance < .015) { break; }
        float next = interval.x + length_km*pow(float(i)/count,power);
        float step_size = next-previous;
        float spread = mix(.16,.94,smoothstep(.09,.52,step_size/cloud_field.z));
        float t = mix(previous,next,.5+spread*(jitter-.5));
        previous = next;
        vec3 p = ray*t;
        float height = altitude_at(eye,ray.y,t);
        float density = cloud_density(p,height,step_size/cloud_field.z);
        if (density < .004) { continue; }
        float sun_up = sun_visibility(height,sun_direction.y);
        float shadow = 0.0;
        if (sun_up > .01) {
            vec3 offset = sun_direction.xyz*clamp(.34*cloud_layer.w,.11,.7);
            shadow = cloud_density(p+offset,height+offset.y,max(.4,step_size/cloud_field.z));
        }
        vec3 ambient = mix(vec3(.005,.009,.021)*(1.0+moon_fill*2.7), vec3(.21,.28,.42),1.0-night);
        vec3 lighting = ambient + sunlight*(sun_up*(.80+facing*.73)*exp(-density*.48-shadow*4.2));
        float haze = smoothstep(5.0,42.0,t)*.96;
        lighting = mix(lighting,horizon_light,haze);
        float opacity = 1.0-exp(-3.1*density*step_size*(1.0-smoothstep(34.0,max_distance,t)));
        color += (transmittance*opacity)*lighting;
        transmittance *= 1.0-opacity;
    }
}
vec3 skybox_clouds(vec3 ray, float eye, float night, float limit, vec3 sky) {
    const float layer_fraction = .46;
    float height = cloud_layer.z+cloud_layer.w*layer_fraction;
    vec2 shell = sphere_range(eye,ray.y,height);
    float t = eye < height ? shell.y : shell.x;
    if (t <= 0.0 || t >= min(limit,44.0)) { return sky; }
    vec3 p = ray*t;
    float density = cloud_density(p,height,mix(.17,.6,smoothstep(6.0,30.0,t)));
    float opacity = (1.0-exp(-density*2.9*cloud_layer.w))*(1.0-smoothstep(16.0,44.0,t));
    float lit = sun_visibility(height,sun_direction.y);
    float rim = pow(max(0.0,dot(ray,sun_direction.xyz)),10.0);
    vec3 light = mix(vec3(.013,.021,.042),vec3(.28,.39,.56),1.0-night);
    vec3 sunlight = mix(vec3(1.22,.52,.29),vec3(1.0,.97,.92),smoothstep(.015,.39,sun_direction.y));
    light += sunlight*lit*(.64+.66*rim)*exp(-density*.8);
    light = mix(light,sky,smoothstep(5.0,33.0,t)*.82);
    return mix(sky,light,opacity);
}
vec3 evaluate_sky(vec3 ray) {
    float eye = sky_options.x;
    vec2 atmosphere = sphere_range(eye,ray.y,air_top);
    vec2 ground = sphere_range(eye,ray.y,0.0);
    bool sees_ground = ground.y > 0.0 && ground.x > 0.0;
    float atmosphere_end = max(0.0,atmosphere.y);
    float ground_horizon = sqrt(eye*(2.0*planet_radius+eye))/(planet_radius+eye);
    float ground_weight = sees_ground ? smoothstep(0.0,.048,-ray.y-ground_horizon) : 0.0;
    float limit = sees_ground ? mix(atmosphere_end,ground.x,ground_weight) : atmosphere_end;
    float night = 1.0-smoothstep(-.16,.028,sun_direction.y);
    vec3 transmittance;
    float mie = mix(.0035,.027,sky_options.y);
    vec3 sky = air_light(ray,eye,limit,mie,transmittance);
    if (sees_ground) {
        vec3 ground_color = mix(vec3(.068,.082,.103),vec3(.003,.005,.011),night);
        sky += ground_color * transmittance * ground_weight;
    } else {
        sky += mix(vec3(.007,.011,.021),vec3(.003,.007,.019),night);
        sky += moon_light(ray,night,transmittance);
        float moon_glow = pow(max(0.0,dot(ray,moon_direction.xyz)),180.0);
        sky += vec3(.022,.031,.052)*moon_glow*night*celestials.x*celestials.y*transmittance;
        if (celestials.z > 0.0 && night > .01) { sky += night_stars(ray,night)*transmittance; }
        const float radius = .00466;
        float aa = celestials.w*.65;
        float disc = 1.0-smoothstep(max(0.0,radius-aa),radius+aa,angular_distance(ray,sun_direction.xyz));
        // The reflected disc represents its covered solid angle at probe resolution.
        float subpixel = radius/(radius+aa);
        float energy = sky_pass.w > .5 ? min(1.0,1.6*subpixel*subpixel) : 1.0;
        sky += sun_direction.w * disc * energy * transmittance * vec3(32,28,22);
    }
    if (cloud_layer.x > 0.0 && cloud_layer.y > 0.0) {
        if (sky_pass.x > .5) {
            return skybox_clouds(ray,eye,night,sees_ground ? ground.x : limit,sky)*sky_options.z;
        }
        vec2 outer = sphere_range(eye,ray.y,cloud_layer.z+cloud_layer.w);
        vec2 inner = sphere_range(eye,ray.y,cloud_layer.z);
        outer = vec2(max(0.0,outer.x),min(outer.y,sees_ground ? ground.x : limit));
        vec3 clouds = vec3(0.0);
        float cloud_transmittance = 1.0;
        if (inner.y > inner.x) {
            march_clouds(vec2(outer.x,min(outer.y,inner.x)),ray,eye,night,sky,clouds,cloud_transmittance);
            march_clouds(vec2(max(outer.x,inner.y),outer.y),ray,eye,night,sky,clouds,cloud_transmittance);
        } else {
            march_clouds(outer,ray,eye,night,sky,clouds,cloud_transmittance);
        }
        sky = sky*cloud_transmittance + clouds;
    }
    return sky*sky_options.z;
}
void main() {
    if (sky_pass.w > .5) {
        float longitude = screen.x*3.14159265;
        float latitude = screen.y*sky_pass.z*1.57079633;
        vec3 ray = vec3(sin(longitude)*cos(latitude),sin(latitude),-cos(longitude)*cos(latitude));
        vec3 radiance = evaluate_sky(ray);
        if (sky_pass.y > 0.0) { radiance = sqrt(clamp(radiance*sky_pass.y,vec3(0.0),vec3(1.0))); }
        frag_color = vec4(radiance,1.0);
        return;
    }
    vec3 ray = normalize(camera_forward.xyz+screen.x*camera_right.xyz+screen.y*camera_up.xyz);
    vec3 sky = evaluate_sky(ray);
    if (sky_options.w < .5) {
        // Match the direct renderer's linear output range without clipping the sun halo.
        sky = sky/(1.0+sky);
    }
    // Subtle stable dithering reduces contour bands in dark sky gradients.
    float day = smoothstep(-.16,.028,sun_direction.y);
    float dither = (hash31(vec3(gl_FragCoord.xy,7.0))-.5)*mix(.35,1.0,day)/255.0;
    frag_color = vec4(max(vec3(0.0),sky+dither),1.0);
}
@end
@program atmosphere atmosphere_vs atmosphere_fs
@fs sky_filter_fs
in vec2 screen;
out vec4 frag_color;
layout(binding=0) uniform sky_filter_params { vec4 filter_options; }; // Source mip, Y sign, sqrt-encoded flag.
layout(binding=0) uniform texture2D sky_radiance;
layout(binding=0) uniform sampler sky_radiance_sampler;
vec3 filtered_tap(ivec2 pixel, int mip) {
    vec3 c=texelFetch(sampler2D(sky_radiance,sky_radiance_sampler),pixel,mip).rgb;
    return filter_options.z>.5 ? c*c : c;
}
void main() {
    int mip=int(filter_options.x);
    ivec2 extent=textureSize(sampler2D(sky_radiance,sky_radiance_sampler),mip);
    vec2 uv=vec2(screen.x,-screen.y*filter_options.y)*.5+.5;
    ivec2 first=clamp(ivec2(uv*vec2(extent/2))*2,ivec2(0),extent-2);
    vec3 value=.25*(filtered_tap(first,mip)+filtered_tap(first+ivec2(0,1),mip)+
        filtered_tap(first+ivec2(1,0),mip)+filtered_tap(first+ivec2(1,1),mip));
    frag_color=vec4(filter_options.z>.5 ? sqrt(value) : value,1);
}
@end
@program sky_filter atmosphere_vs sky_filter_fs
