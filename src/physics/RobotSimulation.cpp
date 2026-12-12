#include <minvex/RobotSimulation.h>

#include <mujoco/mujoco.h>

#include <algorithm>
#include <cmath>

namespace lv {
namespace {

std::string Name(const mjModel* model, int kind, int index) {
    const auto* name=mj_id2name(model,kind,index);
    return name ? name : "";
}

int Id(const mjModel* model, int kind, std::string_view name) {
    if (name.empty() || name.find('\0')!=std::string_view::npos) { return -1; }
    return mj_name2id(model,kind,std::string(name).c_str());
}

Vec3 ToYUp(const mjtNum* v) {
    return {static_cast<float>(v[0]),static_cast<float>(v[2]),static_cast<float>(-v[1])};
}

Quaternion ToYUpRotation(const mjtNum* q) {
    const auto axis=ToYUp(q+1);
    return {axis.X,axis.Y,axis.Z,static_cast<float>(q[0])};
}

bool Finite(Vec3 value) {
    return std::isfinite(value.X) && std::isfinite(value.Y) && std::isfinite(value.Z);
}

RobotGeometryKind GeometryKind(int shape) {
    switch (shape) {
    case mjGEOM_PLANE: return RobotGeometryKind::Plane;
    case mjGEOM_SPHERE: return RobotGeometryKind::Sphere;
    case mjGEOM_CAPSULE: return RobotGeometryKind::Capsule;
    case mjGEOM_CYLINDER: return RobotGeometryKind::Cylinder;
    case mjGEOM_BOX: return RobotGeometryKind::Box;
    default: return RobotGeometryKind::Other;
    }
}

template<class T>
Result<T> Fail(ErrorCode code,std::string message,const std::filesystem::path& source={}) {
    return Result<T>::Failure({code,std::move(message),{},source});
}

} // namespace

struct RobotSimulation::State {
    std::unique_ptr<mjModel,decltype(&mj_deleteModel)> Model{nullptr,mj_deleteModel};
    std::unique_ptr<mjData,decltype(&mj_deleteData)> Data{nullptr,mj_deleteData};
    std::vector<RobotGeometry> Geometries;

    bool HasWarning() const {
        for (const auto code : {mjWARN_BADQPOS,mjWARN_BADQVEL,mjWARN_BADQACC,mjWARN_BADCTRL}) {
            if (Data->warning[code].number) { return true; }
        }
        return false;
    }
};

RobotSimulation::RobotSimulation(std::unique_ptr<State> state) : state_(std::move(state)) {}
RobotSimulation::~RobotSimulation()=default;
RobotSimulation::RobotSimulation(RobotSimulation&&) noexcept=default;
RobotSimulation& RobotSimulation::operator=(RobotSimulation&&) noexcept=default;

Result<RobotSimulation> RobotSimulation::Load(const std::filesystem::path& source) {
    if (mj_version()!=mjVERSION_HEADER) {
        return Fail<RobotSimulation>(ErrorCode::UnsupportedFeature,"MuJoCo library and header versions differ.",source);
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(source,error)) {
        return Fail<RobotSimulation>(ErrorCode::AssetLoad,"The robot model file cannot be read.",source);
    }
    auto state=std::make_unique<State>();
    std::array<char,1024> diagnostics{};
    const auto path=source.u8string();
    state->Model.reset(mj_loadXML(reinterpret_cast<const char*>(path.c_str()),nullptr,diagnostics.data(),static_cast<int>(diagnostics.size())));
    if (!state->Model) { return Fail<RobotSimulation>(ErrorCode::AssetLoad,diagnostics.data(),source); }
    auto* model=state->Model.get();
    model->opt.disableflags |= mjDSBL_AUTORESET;
    state->Data.reset(mj_makeData(model));
    if (!state->Data) { return Fail<RobotSimulation>(ErrorCode::InsufficientResource,"Cannot allocate the simulation state.",source); }
    mj_forward(model,state->Data.get());
    if (state->HasWarning()) { return Fail<RobotSimulation>(ErrorCode::InvalidData,"The reference pose produced invalid dynamics.",source); }
    state->Geometries.reserve(static_cast<std::size_t>(model->ngeom));
    for (int id=0;id<model->ngeom;++id) {
        const auto* size=model->geom_size+3*id;
        const auto kind=GeometryKind(model->geom_type[id]);
        const auto material=model->geom_matid[id];
        const auto* color=material>=0 ? model->mat_rgba+4*material : model->geom_rgba+4*id;
        const auto x=static_cast<float>(size[0]),y=static_cast<float>(size[1]),z=static_cast<float>(size[2]);
        state->Geometries.push_back({Name(model,mjOBJ_GEOM,id),Name(model,mjOBJ_BODY,model->geom_bodyid[id]),kind,
            kind==RobotGeometryKind::Box ? Vec3{x,z,y} : Vec3{x,y,z}, {color[0],color[1],color[2],color[3]}});
    }
    return Result<RobotSimulation>::Success(RobotSimulation(std::move(state)));
}

double RobotSimulation::Time() const noexcept { return state_->Data->time; }
double RobotSimulation::TimeStep() const noexcept { return state_->Model->opt.timestep; }

Result<void> RobotSimulation::SetControl(std::string_view actuator,double value,std::size_t input) {
    const auto* model=state_->Model.get();
    const auto id=Id(model,mjOBJ_ACTUATOR,actuator);
    if (id<0 || input>=static_cast<std::size_t>(model->actuator_ctrlnum[id]) || !std::isfinite(value)) {
        return Fail<void>(ErrorCode::InvalidArgument,"A known actuator input and finite command are required.");
    }
    const auto slot=static_cast<std::size_t>(model->actuator_ctrladr[id])+input;
    if (model->actuator_ctrllimited[slot]) {
        const auto* range=model->actuator_ctrlrange+2*slot;
        if (value<range[0] || value>range[1]) { return Fail<void>(ErrorCode::InvalidArgument,"The command is outside the actuator control range."); }
    }
    state_->Data->ctrl[slot]=static_cast<mjtNum>(value);
    return Result<void>::Success();
}

Result<void> RobotSimulation::SetMocapPosition(std::string_view body,Vec3 position) {
    const auto* model=state_->Model.get();
    const auto id=Id(model,mjOBJ_BODY,body);
    if (id<0 || model->body_mocapid[id]<0 || !Finite(position)) {
        return Fail<void>(ErrorCode::InvalidArgument,"A mocap body and a finite world position are required.");
    }
    auto* dest=state_->Data->mocap_pos+3*model->body_mocapid[id];
    dest[0]=position.X;
    dest[1]=-position.Z;
    dest[2]=position.Y;
    return Result<void>::Success();
}

Result<void> RobotSimulation::SetBodyTorque(std::string_view body,Vec3 torque) {
    const auto id=Id(state_->Model.get(),mjOBJ_BODY,body);
    if (id<=0 || !Finite(torque)) { return Fail<void>(ErrorCode::InvalidArgument,"A known body and a finite torque are required."); }
    auto* dest=state_->Data->xfrc_applied+6*id+3;
    dest[0]=torque.X;
    dest[1]=-torque.Z;
    dest[2]=torque.Y;
    return Result<void>::Success();
}

Result<void> RobotSimulation::SetSlidingFriction(std::string_view geometry,double coefficient) {
    const auto id=Id(state_->Model.get(),mjOBJ_GEOM,geometry);
    if (id<0 || !std::isfinite(coefficient) || coefficient<0) {
        return Fail<void>(ErrorCode::InvalidArgument,"A known geometry and finite nonnegative friction are required.");
    }
    state_->Model->geom_friction[3*id]=static_cast<mjtNum>(coefficient);
    return Result<void>::Success();
}

Result<RobotBodyState> RobotSimulation::Body(std::string_view name) const {
    const auto* model=state_->Model.get();
    const auto id=Id(model,mjOBJ_BODY,name);
    if (id<0) { return Fail<RobotBodyState>(ErrorCode::InvalidArgument,"Unknown body name."); }
    const auto* data=state_->Data.get();
    mjtNum velocity[6]{};
    mj_objectVelocity(model,data,mjOBJ_XBODY,id,velocity,0);
    return Result<RobotBodyState>::Success({{ToYUp(data->xpos+3*id),ToYUpRotation(data->xquat+4*id)},
        ToYUp(velocity+3),ToYUp(velocity)});
}

Result<RobotJointState> RobotSimulation::Joint(std::string_view name) const {
    const auto* model=state_->Model.get();
    const auto id=Id(model,mjOBJ_JOINT,name);
    if (id<0) { return Fail<RobotJointState>(ErrorCode::InvalidArgument,"Unknown joint name."); }
    if (model->jnt_type[id]!=mjJNT_HINGE && model->jnt_type[id]!=mjJNT_SLIDE) {
        return Fail<RobotJointState>(ErrorCode::UnsupportedFeature,"Scalar joint telemetry requires a hinge or slide joint.");
    }
    const auto* data=state_->Data.get();
    const auto dof=model->jnt_dofadr[id];
    RobotJointState result{data->qpos[model->jnt_qposadr[id]],data->qvel[dof],data->qfrc_actuator[dof],{}};
    if (model->jnt_limited[id]) { result.Limits=std::array<double,2>{model->jnt_range[2*id],model->jnt_range[2*id+1]}; }
    return Result<RobotJointState>::Success(result);
}

Result<void> RobotSimulation::Step(std::size_t ticks) {
    if (ticks>10000) { return Fail<void>(ErrorCode::InvalidArgument,"A call can advance at most 10,000 fixed ticks."); }
    auto* model=state_->Model.get();
    auto* data=state_->Data.get();
    for (std::size_t tick=0;tick<ticks && !state_->HasWarning();++tick) { mj_step(model,data); }
    if (!state_->HasWarning()) { mj_forward(model,data); }
    if (state_->HasWarning()) { return Fail<void>(ErrorCode::InvalidState,"Invalid dynamics. Reset the simulation before stepping again."); }
    return Result<void>::Success();
}

void RobotSimulation::Reset() {
    mj_resetData(state_->Model.get(),state_->Data.get());
    mj_forward(state_->Model.get(),state_->Data.get());
}

const std::vector<RobotGeometry>& RobotSimulation::Geometries() const noexcept { return state_->Geometries; }

std::vector<Transform> RobotSimulation::GeometryPoses() const {
    const auto* data=state_->Data.get();
    std::vector<Transform> result;
    result.reserve(state_->Geometries.size());
    for (std::size_t id=0;id<state_->Geometries.size();++id) {
        result.push_back({ToYUp(data->geom_xpos+3*id),ToYUpRotation(data->geom_xquat+4*id)});
    }
    return result;
}

std::vector<RobotContact> RobotSimulation::Contacts() const {
    const auto* data=state_->Data.get();
    std::vector<RobotContact> result;
    result.reserve(static_cast<std::size_t>(data->ncon));
    for (int index=0;index<data->ncon;++index) {
        const auto& contact=data->contact[index];
        if (contact.geom[0]<0 || contact.geom[1]<0) { continue; }
        mjtNum force[6]{};
        mj_contactForce(state_->Model.get(),data,index,force);
        result.push_back({static_cast<std::size_t>(contact.geom[0]),static_cast<std::size_t>(contact.geom[1]),
            ToYUp(contact.pos),ToYUp(contact.frame),contact.dist,force[0]});
    }
    return result;
}

} // namespace lv
