#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Chame todo frame enquanto o ocarina (ou o painel de config) estiver ativo.
// Abre o microfone sob demanda e o fecha sozinho após ~3 s sem ser chamada.
//   octaveShift: -3..3  (desloca o registro; resolve "meu Ré saiu como Ré agudo")
//   sensitivity: 0..100 (maior = capta sons mais fracos)
//   tuningCents: -50..50 (afinação do instrumento em centésimos de semitom)
void MicOcarina_Poll(int octaveShift, int sensitivity, int tuningCents);

// Nota detectada agora: 0=D4(A) 1=F4(C-baixo) 2=A4(C-direita) 3=B4(C-esquerda) 4=D5(C-cima), -1=nenhuma
int MicOcarina_GetNote(void);

// Última frequência detectada em Hz (0 se nenhuma). Útil para calibrar.
float MicOcarina_GetDebugHz(void);

// Nota MIDI (fracionária, já com afinação e oitava aplicadas) da última frequência detectada; 0 se nenhuma.
float MicOcarina_GetDebugMidi(void);

// Intensidade do som captado: 0 = silêncio real, até ~0.17 = som abaixo do
// limiar (ainda audível no indicador), 0.18..1 = acima do limiar.
// Usado pelo indicador visual; vale 0 sempre que o microfone está fechado.
float MicOcarina_GetLevel(void);

// Modo tolerante: em vez de ignorar sons fora de D/F/A/B (Dó, Mi, Sol e sustenidos/bemóis), mapeia cada um
// para a nota válida mais próxima. Ajuda com voz e violão. Pode ser chamada a qualquer momento.
void MicOcarina_SetTolerant(int enabled);

// Noise gate 0..100 (higher rejects more room noise) and stability
// 0=relaxed, 1=balanced, 2=strict. Safe to call every frame.
void MicOcarina_SetOptions(int noiseGate, int stability);

// Latest candidate before the stability vote accepts it (-1 = none), pitch
// confidence 0..1, and signed cents from that candidate. These drive the
// staff glow and calibration UI; only MicOcarina_GetNote() plays a note.
int MicOcarina_GetCandidateNote(void);
float MicOcarina_GetConfidence(void);
float MicOcarina_GetCentsOffset(void);
float MicOcarina_GetNoiseFloor(void);

// Raw nearest pitch before the level/confidence/off-pitch gates reject it
// (-1 = no pitch detected). Cents/confidence/Hz describe this raw pitch, so
// the UI can show what was heard even when it is not voted in. Auto-octave
// locks one transposition per phrase: humming B3 D4 A3 reads B4 D5 A4.
int MicOcarina_GetRawCandidateNote(void);

// Why the raw pitch is not (yet) a voted note:
// 0 accepted/candidate, 1 too quiet, 2 noise gate, 3 low confidence,
// 4 off pitch, 5 no clear pitch.
int MicOcarina_GetRejectReason(void);

// Encerra tudo (também é registrado via atexit).
void MicOcarina_Stop(void);

// Explicit product state for the pill/settings calibration:
// 0 off, 1 waiting for permission, 2 permission denied, 3 device failed to
// open, 4 listening (quiet), 5 hearing sound.
int MicOcarina_GetState(void);

// Auto-octave transposition currently applied, in octaves (0, +-1, +-2).
int MicOcarina_GetRegisterOffset(void);

#ifdef __cplusplus
}
#endif
