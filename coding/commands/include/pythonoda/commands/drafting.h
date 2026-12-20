#pragma once
#include <pythonoda/oda/drawing.h>

namespace pythonoda::drafting
{
using Batch = std::vector<oda::Edit>;
using Handles = std::vector<Handle>;
Batch mirror(const Handles &ids, Point3d a, Point3d b);
Batch rectangular(const Handles &ids, int rows, int columns, double dx, double dy);
Batch polar(const Handles &ids, Point3d base, int count, double degrees);
Batch extend(const ModelSnapshot &model, Handle target, const Handles &edges, Point3d pick);
Batch fillet(const ModelSnapshot &model, Handle a, Point3d pickA, Handle b, Point3d pickB, double radius);
} // namespace pythonoda::drafting
