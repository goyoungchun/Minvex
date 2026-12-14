"""Generate independent IFC4, STEP assembly and imperial IGES integration fixtures."""
import argparse
from importlib import metadata, util
from pathlib import Path
import json
import math
import subprocess
import sys


def building(path):
    import ifcopenshell.api as api
    import numpy as np

    f = api.run("project.create_file", version="IFC4")

    def entity(kind, name):
        return api.run("root.create_entity", f, ifc_class="Ifc"+kind, name=name)

    project = entity("Project", "Campus")
    api.run("unit.assign_unit", f)
    context = api.run("context.add_context", f, context_type="Model")
    body = api.run("context.add_context", f, context_type="Model", context_identifier="Body",
                   target_view="MODEL_VIEW", parent=context)
    building = entity("Building", "Lab")
    api.run("aggregate.assign_object", f, products=[building], relating_object=project)
    ground, upper = entity("BuildingStorey", "Ground"), entity("BuildingStorey", "Upper")
    api.run("aggregate.assign_object", f, products=[ground, upper], relating_object=building)

    def place(obj, x, y, z, width, height, depth):
        rep = api.run("geometry.add_wall_representation", f, context=body, length=width,
                      height=height, thickness=depth)
        api.run("geometry.assign_representation", f, product=obj, representation=rep)
        transform = np.eye(4)
        transform[:3, 3] = (x,y,z)
        api.run("geometry.edit_object_placement", f, product=obj, matrix=transform)

    for i, level in enumerate((ground,upper)):
        wall = entity("Wall", "Wall "+str(i))
        api.run("spatial.assign_container", f, products=[wall], relating_structure=level)
        place(wall, 0, 0, 3*i, 5, 3, .2)
        if not i:
            opening = entity("OpeningElement", "Window void")
            place(opening, 1, -.1, 1, 2, 1.5, .4)
            api.run("feature.add_feature", f, feature=opening, element=wall)
    f.write(str(path))


def part(path):
    from OCP.BRepPrimAPI import BRepPrimAPI_MakeBox, BRepPrimAPI_MakeCylinder
    cylinder = BRepPrimAPI_MakeCylinder(25.4, 50.8).Shape()
    if path.suffix == ".iges":
        from OCP.IGESControl import IGESControl_Writer
        writer = IGESControl_Writer("IN", 1)
        if not writer.AddShape(cylinder) or not writer.Write(str(path)):
            raise RuntimeError("Cannot write IGES fixture")
        return

    from OCP.gp import gp_Trsf, gp_Vec
    from OCP.STEPCAFControl import STEPCAFControl_Writer
    from OCP.STEPControl import STEPControl_AsIs
    from OCP.IFSelect import IFSelect_RetDone
    from OCP.TCollection import TCollection_ExtendedString
    from OCP.TDataStd import TDataStd_Name
    from OCP.TDocStd import TDocStd_Document
    from OCP.TopLoc import TopLoc_Location
    from OCP.XCAFDoc import XCAFDoc_DocumentTool

    doc = TDocStd_Document(TCollection_ExtendedString("BinXCAF"))
    tool = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
    assembly = tool.NewShape()
    TDataStd_Name.Set_s(assembly, TCollection_ExtendedString("Fixture"))
    for name, shape, offset in (("Drum", cylinder, 100), ("Base", BRepPrimAPI_MakeBox(40,30,10).Shape(), 0)):
        label = tool.AddShape(shape, False)
        TDataStd_Name.Set_s(label, TCollection_ExtendedString(name))
        tr = gp_Trsf()
        tr.SetTranslation(gp_Vec(offset,0,0))
        tool.AddComponent(assembly, label, TopLoc_Location(tr))
    tool.UpdateAssemblies()
    writer = STEPCAFControl_Writer()
    if not writer.Transfer(doc, STEPControl_AsIs) or writer.Write(str(path)) != IFSelect_RetDone:
        raise RuntimeError("Cannot write STEP fixture")


def main():
    formats = ("ifc", "step", "iges")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("converter", type=Path)
    parser.add_argument("directory", type=Path)
    parser.add_argument("consumer", type=Path)
    parser.add_argument("--format", choices=formats)
    args = parser.parse_args()
    directory = args.directory
    directory.mkdir(exist_ok=True, parents=True)
    ran = False
    for ext in ([args.format] if args.format else formats):
        package, module = ("ifcopenshell", "ifcopenshell") if ext == "ifc" else ("cadquery-ocp-novtk", "OCP")
        if util.find_spec(module) is None:
            print(f"Skipped {ext} because {module} is missing. Install {package}.")
            continue
        try:
            version = metadata.version(package)
        except metadata.PackageNotFoundError:
            version = getattr(__import__(module), "__version__", "unknown")
        path = directory / ("fixture." + ext)
        output = path.with_suffix(path.suffix+".json")
        command = [sys.executable, args.converter, path, output, "--deflection-mm", ".05"]
        # A rejected file must leave the previous output intact. Retry the
        # same paths with a real model and load the result in the C++ SDK.
        path.write_bytes(b"not an exchange model\n")
        previous = b'{"previous":true}'
        output.write_bytes(previous)
        rejected = subprocess.run(command, capture_output=True, timeout=30)
        if rejected.returncode != 1 or not rejected.stderr or output.read_bytes() != previous:
            raise RuntimeError(f"{ext}: malformed input not safely rejected ({rejected.returncode})")
        (building if ext == "ifc" else part)(path)
        subprocess.run(command, check=True, timeout=60)
        data = json.loads(output.read_text(encoding="utf-8"))
        if data["source"] != ext.upper():
            raise RuntimeError(f"Unexpected model source: {data['source']}")
        print(data["source"], data["unit"], data["metersPerUnit"],
              [(n["name"],n["parent"],n.get("bounds")) for n in data["nodes"]])
        if path.suffix == ".step":
            drum = next(n for n in data["nodes"] if n["name"]=="Drum")
            errors = []
            for i in range(0,len(drum["indices"]),3):
                a,b,c = (drum["vertices"][j] for j in drum["indices"][i:i+3])
                if max(a[1],b[1],c[1]) == min(a[1],b[1],c[1]):
                    continue
                for p,q in ((a,b),(b,c),(c,a)):
                    r = math.hypot((p[0]+q[0])*.5-.1,(p[2]+q[2])*.5)
                    errors.append(abs(r-.0254))
            print("Cylinder maximum edge midpoint error (m)", max(errors))
            if max(errors) > .00005:
                raise RuntimeError("Cylinder tessellation exceeds 0.05 mm")
        subprocess.run([args.consumer, output, "--check-fixture"], check=True, timeout=20)
        print(json.dumps({"format": ext, "module": module, "version": version, "nodes": len(data["nodes"]),
                          "unit": data["unit"], "recovered": True, "cppLoad": True}))
        ran = True
    if not ran:
        sys.exit(77)


if __name__=="__main__":
    main()
