#pragma once
#include <QIcon>

namespace agentcad::ui
{
enum class Glyph
{
    Brand,
    New,
    Open,
    Save,
    Copy,
    Undo,
    Redo,
    Select,
    Line,
    Circle,
    Polyline,
    Arc,
    Rectangle,
    Duplicate,
    Rotate,
    Offset,
    Trim,
    Dimension,
    Text,
    Block,
    Cylinder,
    Sphere,
    Extrude,
    Array,
    Mirror,
    Extend,
    Fillet,
    Ortho,
    Move,
    Erase,
    Zoom,
    Grid,
    Snap,
    Record,
    Run,
    Plugin,
    Help,
    Layers,
    Layer,
    Properties,
    Console,
    PythonConsole,
    Assistant,
    Search,
    Add,
    Assign,
    Visible,
    Hidden,
    Lock,
    Unlock,
    Edit,
    Document,
    Float,
    Close,
    Menu,
    Layout
};

/// 用对应的图标引擎构造 Qt 图标。
/// @param glyph 图案标识。
QIcon icon(Glyph glyph);
} // namespace agentcad::ui
