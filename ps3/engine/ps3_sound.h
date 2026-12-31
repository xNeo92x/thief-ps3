// Console commands for tests of the sound.
#ifndef PS3_ENGINE_SOUND_H
#define PS3_ENGINE_SOUND_H

// record name seconds   writes what is played to USRDIR/name.raw: 48 kHz,
//                       stereo, 32-bit floats, big-endian
// sounds 0|1            prints every sound that starts
// mute 0|1              silent output, everything else goes on (recordings, too)
bool Ps3SoundCommand(const char *command, const char *arguments);

#endif
