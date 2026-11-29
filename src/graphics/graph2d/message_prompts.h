#ifndef GRAPH2D_MESSAGE_PROMPTS_H
#define GRAPH2D_MESSAGE_PROMPTS_H

// The translated Japanese font has no cells at these indices in bank 6.
// These values are used only in the loaded teaching messages.
enum class InlinePromptGlyph : unsigned char
{
    Menu = 0xe0,
    RaiseCamera,
    Shutter,
    ShutterAlternate,
    QuickTurn,
    SpecialAbility,
    FinderAim,
    FinderMove,
};

#endif
