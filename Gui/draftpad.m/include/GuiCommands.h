/// @file GuiCommands.h
/// The window as commands: what it shows, what is selected, which tool is
/// active, a picture of it, a PDF. Scripts and agents that reach a
/// running draftpad have them beside those of the drawing.
#pragma once

class Core;
class MainWindow;

// @impl 0f87-6b30-e7c2-234d
/// Registers view.*, selection.* and tool.*, acting on a window, which
/// must live as long as the core serves requests. They change no drawing
/// and are in no undo; another client than the user drives the window
/// only while it holds a lease of scope gui or both.
void addGuiCommands(Core &core, MainWindow &window);
