#pragma once
#include "drawing_impl.h"
#include <DbEntity.h>

namespace pythonoda::oda::detail
{
bool isSolid(const OdDbEntity *entity);
bool inspectSolid(const OdDbEntity *entity, EntityInfo &info);
void validateProfile(OdDbDatabase *db, const ExtrudeProfile &op);
void validateOperands(OdDbDatabase *db, const CombineSolids &op);
bool interferes(OdDbDatabase *db, Handle first, Handle second);
Handle perform(OdDbDatabase *db, const AddSolid &op);
Handle perform(OdDbDatabase *db, const ExtrudeProfile &op);
Handle perform(OdDbDatabase *db, const RotateSolid &op);
Handle perform(OdDbDatabase *db, const CombineSolids &op);
} // namespace pythonoda::oda::detail
