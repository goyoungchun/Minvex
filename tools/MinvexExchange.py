"""Optional offline IFC / STEP / IGES conversion for the Minvex C++ SDK."""
import argparse
import json
import math
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def xyz(p, scale=1.):
    # Both source adapters use Z up. Rotate to Minvex Y up without reflection.
    x, y, z = p
    return [x * scale, z * scale, -y * scale]


class Document:
    def __init__(self, source, unit, meters):
        require(math.isfinite(meters) and meters > 0, "Invalid source unit")
        self.nodes = []
        self.data = dict(format="MinvexExchange", version=1, source=source,
                         unit=unit, metersPerUnit=meters, nodes=self.nodes)
        self.indices = 0

    def node(self, name, kind, parent=None, **fields):
        require(len(self.nodes) < 4096, "Too many parts")
        name = str(name or kind)
        require(len(name.encode("utf-8")) <= 1024 and "\0" not in name, "Invalid part name")
        self.indices += len(fields.get("indices", []))
        require(self.indices <= 999999, "Too many triangle corners, increase deflection")
        self.nodes.append(dict(name=name, kind=kind, parent=parent, **fields))
        return len(self.nodes) - 1

    def save(self, path):
        require(self.indices, "No renderable surfaces")
        raw = json.dumps(self.data, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode("utf-8")
        require(len(raw) <= 64 * 1024 * 1024, "Exchange document exceeds 64 MiB")
        path.write_bytes(raw)


def bounds(points):
    return [[fn(axis) for axis in zip(*points)] for fn in (min, max)]


def convert_ifc(path, tolerance):
    import ifcopenshell
    import ifcopenshell.geom as geom
    import ifcopenshell.util.unit as units
    import ifcopenshell.util.element as elements

    model = ifcopenshell.open(str(path))
    unit = units.get_project_unit(model, "LENGTHUNIT")
    require(unit is not None, "Missing IFC length unit")
    doc = Document("IFC", units.get_full_unit_name(unit), units.calculate_unit_scale(model))
    settings = geom.settings()
    settings.set("use-world-coords", True)
    settings.set("mesher-linear-deflection", tolerance)
    # IfcOpenShell returns SI metres with openings subtracted by default.
    groups = {}

    def group(item, depth=0):
        if item is None:
            return None
        require(depth < 128, "Invalid IFC hierarchy")
        if item.id() not in groups:
            parent = group(elements.get_aggregate(item), depth + 1)
            groups[item.id()] = doc.node(item.Name, item.is_a(), parent)
        return groups[item.id()]

    def geometry(item):
        shape = geom.create_shape(settings, item)
        raw = shape.geometry.verts
        points = [xyz(raw[i:i+3]) for i in range(0, len(raw), 3)]
        indices = list(shape.geometry.faces)
        require(points and indices, f"No faces in IFC #{item.id()}")
        return dict(bounds=bounds(points), vertices=points, indices=indices)

    for level in model.by_type("IfcBuildingStorey"):
        group(level)
    for item in model.by_type("IfcElement"):
        if item.is_a("IfcOpeningElement") or not item.Representation:
            continue
        parent = group(elements.get_container(item))
        part = doc.node(item.Name, item.is_a(), parent, **geometry(item))
        for relation in getattr(item, "HasOpenings", ()):
            opening = relation.RelatedOpeningElement
            # A void is metadata only, never draw it back over the subtracted wall.
            doc.node(opening.Name, opening.is_a(), part, bounds=geometry(opening)["bounds"])
    return doc


def convert_cad(path, tolerance, step):
    from OCP.Bnd import Bnd_Box
    from OCP.BRep import BRep_Tool
    from OCP.BRepAdaptor import BRepAdaptor_Surface
    from OCP.BRepBndLib import BRepBndLib
    from OCP.BRepMesh import BRepMesh_IncrementalMesh
    from OCP.GeomAbs import GeomAbs_Cylinder
    from OCP.IFSelect import IFSelect_RetDone
    from OCP.IGESCAFControl import IGESCAFControl_Reader
    from OCP.STEPCAFControl import STEPCAFControl_Reader
    from OCP.TCollection import TCollection_ExtendedString
    from OCP.TColStd import TColStd_SequenceOfAsciiString
    from OCP.TDataStd import TDataStd_Name
    from OCP.TDF import TDF_Label, TDF_LabelSequence
    from OCP.TDocStd import TDocStd_Document
    from OCP.TopAbs import TopAbs_FACE, TopAbs_REVERSED
    from OCP.TopExp import TopExp_Explorer
    from OCP.TopLoc import TopLoc_Location
    from OCP.TopoDS import TopoDS
    from OCP.XCAFDoc import XCAFDoc_DocumentTool, XCAFDoc_ShapeTool as Tool

    xcaf = TDocStd_Document(TCollection_ExtendedString("BinXCAF"))
    reader = STEPCAFControl_Reader() if step else IGESCAFControl_Reader()
    require(reader.ReadFile(str(path)) == IFSelect_RetDone, "Cannot read CAD file")
    if step:
        lengths = TColStd_SequenceOfAsciiString()
        reader.Reader().FileUnits(lengths, TColStd_SequenceOfAsciiString(), TColStd_SequenceOfAsciiString())
        names = {lengths.Value(i).ToCString().strip().lower() for i in range(1, lengths.Length()+1)}
        require(len(names) == 1, f"Missing or mixed STEP length units: {names}")
        name = names.pop()
        scale = {"millimetre": .001, "centimetre": .01, "metre": 1., "inch": .0254,
                 "foot": .3048, "mm": .001, "m": 1., "in": .0254}.get(name.replace("meter", "metre"))
        require(scale, f"Unsupported STEP unit: {name}")
        doc = Document("STEP", name, scale)
    else:
        header = reader.IGESModel().GlobalSection()
        doc = Document("IGES", header.UnitName().ToCString(), header.UnitValue() * .001)
    require(reader.Transfer(xcaf), "CAD transfer failed")
    shapes = XCAFDoc_DocumentTool.ShapeTool_s(xcaf.Main())
    roots = TDF_LabelSequence()
    shapes.GetFreeShapes(roots)

    def label_name(label):
        name = TDataStd_Name()
        if label.FindAttribute(TDataStd_Name.GetID_s(), name):
            return name.Get().ToExtString()
        return ""

    def part(shape):
        # OCCT import uses millimetres. Measure the B-rep before tessellation.
        box = Bnd_Box()
        BRepBndLib.AddOptimal_s(shape, box, False, False)
        lo, hi = box.Get()[:3], box.Get()[3:]
        limits = bounds([xyz(lo, .001), xyz(hi, .001)])
        mesh = BRepMesh_IncrementalMesh(shape, tolerance * 1000, False, .25, False)
        require(mesh.IsDone(), "Tessellation failed")
        points, indices, radii = [], [], set()
        faces = TopExp_Explorer(shape, TopAbs_FACE)
        while faces.More():
            face = TopoDS.Face_s(faces.Current())
            surface = BRepAdaptor_Surface(face)
            if surface.GetType() == GeomAbs_Cylinder:
                radii.add(surface.Cylinder().Radius() * .001)
            location = TopLoc_Location()
            tri = BRep_Tool.Triangulation_s(face, location)
            require(tri is not None, "Unmeshed CAD face")
            tr = location.Transformation()
            base = len(points) - 1
            for i in range(1, tri.NbNodes()+1):
                points.append(xyz(tri.Node(i).Transformed(tr).Coord(), .001))
            for i in range(1, tri.NbTriangles()+1):
                a, b, c = tri.Triangle(i).Get()
                if face.Orientation() == TopAbs_REVERSED:
                    b, c = c, b
                indices.extend((base+a, base+b, base+c))
            faces.Next()
        require(indices, "CAD leaf has no surface faces")
        return dict(bounds=limits, vertices=points, indices=indices, radii=sorted(radii))

    def visit(label, parent, location, depth):
        require(depth < 128, "Invalid CAD hierarchy")
        referred = TDF_Label()
        if Tool.GetReferredShape_s(label, referred):
            location = location.Multiplied(Tool.GetLocation_s(label))
            label = referred
        name = label_name(label)
        children = TDF_LabelSequence()
        if Tool.GetComponents_s(label, children):
            assembly = doc.node(name, "Assembly", parent)
            for i in range(1, children.Length()+1):
                visit(children.Value(i), assembly, location, depth+1)
        else:
            shape = Tool.GetShape_s(label).Moved(location)
            doc.node(name, "Part", parent, **part(shape))

    for i in range(1, roots.Length()+1):
        visit(roots.Value(i), None, TopLoc_Location(), 0)
    return doc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--deflection-mm", type=float, default=.1)
    args = parser.parse_args()
    require(0 < args.deflection_mm <= 1000, "Invalid linear deflection")
    require(args.output.suffix.lower() == ".json", "Choose a .json output")
    require(args.source.stat().st_size <= 256*1024*1024, "Input exceeds 256 MiB")
    suffix = args.source.suffix.lower()
    tolerance = args.deflection_mm * .001
    if suffix == ".ifc":
        doc = convert_ifc(args.source, tolerance)
    else:
        require(suffix in (".stp", ".step", ".igs", ".iges"), "Expected IFC, STEP or IGES")
        doc = convert_cad(args.source, tolerance, suffix in (".stp", ".step"))
    doc.save(args.output)
    print(f"{doc.data['source']}: {len(doc.nodes)} nodes, {doc.indices//3} triangles")


if __name__ == "__main__":
    main()
