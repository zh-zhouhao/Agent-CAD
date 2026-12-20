#pragma once
#include "drawing_impl.h"
#include <DbEntity.h>

namespace pythonoda::oda::detail
{
OdDbEntityPtr editable(OdDbDatabase *db, Handle handle, OdDb::OpenMode mode, bool boundary = false);
void checkPlanarEntity(OdDbEntity *entity, Vector3d delta = {});
Handle append(OdDbDatabase *db, OdDbEntity *entity, const std::wstring &layer);

void checkBlockReference(const OdDbEntity *entity);
bool annotation(const OdDbEntity *entity);
void inspectAnnotation(const OdDbEntity *entity, EntityInfo &info);
void inspectBlocks(OdDbDatabase *db, ModelSnapshot &model);
void validateAnnotation(OdDbDatabase *db, const AddText &op);
Handle perform(OdDbDatabase *db, const AddText &op);
void validateAnnotation(OdDbDatabase *db, const SetText &op);
Handle perform(OdDbDatabase *db, const SetText &op);
void validateAnnotation(OdDbDatabase *db, const AddDimension &op);
Handle perform(OdDbDatabase *db, const AddDimension &op);
void validateAnnotation(OdDbDatabase *db, const DefineBlock &op);
Handle perform(OdDbDatabase *db, const DefineBlock &op);
void validateAnnotation(OdDbDatabase *db, const InsertBlock &op);
Handle perform(OdDbDatabase *db, const InsertBlock &op);
void validateAnnotation(OdDbDatabase *db, const RenameBlock &op);
Handle perform(OdDbDatabase *db, const RenameBlock &op);
void validateAnnotation(OdDbDatabase *db, const DeleteBlock &op);
Handle perform(OdDbDatabase *db, const DeleteBlock &op);
} // namespace pythonoda::oda::detail
