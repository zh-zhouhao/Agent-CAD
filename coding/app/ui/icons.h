#pragma once
#include <QIcon>

namespace pythonoda::ui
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

QIcon icon(Glyph glyph);
} // namespace pythonoda::ui
