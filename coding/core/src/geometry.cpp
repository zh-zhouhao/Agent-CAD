#include <pythonoda/core/geometry.h>

#include <cmath>
#include <stdexcept>

namespace pythonoda
{
namespace
{
void checkPoint(Point3d p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        throw std::invalid_argument("Coordinates must be finite");
    if (p.z != 0)
        throw std::invalid_argument("Editing requires zero elevation");
}

void checkNormal(Vector3d normal)
{
    if (normal.x != 0 || normal.y != 0 || normal.z != 1)
        throw std::invalid_argument("Editing requires a positive unit Z normal");
}
} // namespace

void validatePlanar(const Line &line)
{
    checkPoint(line.start);
    checkPoint(line.end);
    checkNormal(line.normal);
    const auto length = std::hypot(line.end.x - line.start.x, line.end.y - line.start.y);
    if (!std::isfinite(length) || length <= distanceTolerance)
        throw std::invalid_argument("Line length must be finite and greater than tolerance");
}

void validatePlanar(const Circle &circle)
{
    checkPoint(circle.center);
    checkNormal(circle.normal);
    if (!std::isfinite(circle.radius) || circle.radius <= distanceTolerance)
        throw std::invalid_argument("Circle radius must be finite and greater than tolerance");
}
} // namespace pythonoda
