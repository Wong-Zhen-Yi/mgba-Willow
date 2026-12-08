// Shared Auto Play constants for the local Ollama harness and the Pi extension.
export const gameActions = new Set(['press', 'act', 'act_sequence', 'move_to', 'train_battle']);
export const noteFiles = ['CURRENT_HANDOFF.md', 'POKEMON_EMERALD_OBJECTIVES.md', 'STORY_PROGRESS_NOTES.md'];

export const wrapUp = actions => `You have used ${actions} game actions this turn. Finish the current battle or dialogue, ` +
  'reach a safe point, update CURRENT_HANDOFF.md if you made progress, disconnect, and end with the AUTOPLAY status line.';
