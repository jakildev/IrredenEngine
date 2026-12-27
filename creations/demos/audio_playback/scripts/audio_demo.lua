-- audio_playback demo — drives the IRAudio file-playback
-- substrate end-to-end from Lua. File paths resolve from the exe runtime dir
-- (the engine chdir's there at init), so the demo's data/audio/*.wav assets
-- live at "data/audio/...".
--
-- If no playback device comes up (e.g. a headless CI box), every IRAudio call
-- is a silent no-op, the play* / prepare calls return 0, and the position
-- queries return nil — the script still runs cleanly, it just makes no sound.

-- Master + per-bus mix levels.
IRAudio.setMasterVolume(0.8)
IRAudio.setBusVolume(IRAudio.Bus.MUSIC, 0.6)
IRAudio.setBusVolume(IRAudio.Bus.UI, 0.9)

-- Streamed, looping background music on the Music bus: loaded and held at
-- position 0, then started, swelling in over 1s.
local music = IRAudio.prepareMusic("data/audio/loop.wav", 0.7, true)
print(string.format(
    "audio_demo: prepared music handle=%d duration=%s playing=%s",
    music,
    tostring(IRAudio.soundDuration(music)),
    tostring(IRAudio.isSoundPlaying(music))
))
IRAudio.fadeIn(music, 1000)
IRAudio.startSound(music)

-- A one-shot UI blip, decoded into memory and played once on the UI bus.
local blip = IRAudio.playSound("data/audio/blip.wav", IRAudio.Bus.UI, 1.0, false)

print(string.format("audio_demo: music handle=%d, blip handle=%d", music, blip))

-- A timeline that follows the music reads its frame from the music's position,
-- not from a count of UPDATE ticks. This probe logs the position once, a few
-- frames after the start.
local kProbeFrame = 20
local C_PositionProbe = IRComponent.register("AudioDemoPositionProbe", { frame = 0 })
IREntity.singleton(C_PositionProbe)
local frame = 0
IRSystem.appendSystem(IRTime.UPDATE, IRSystem.registerSystem({
    name = "AudioDemoPositionProbe",
    components = { C_PositionProbe },
    tick = function(arch)
        frame = frame + 1
        if frame == kProbeFrame then
            print(string.format(
                "audio_demo: music position=%s after %d frames",
                tostring(IRAudio.soundPosition(music)),
                frame
            ))
        end
    end,
}))

-- fadeOut(music, 1500) would ramp the music to silence and stop it; left out
-- here so the loop keeps playing for the demo. pauseSound(music) holds its
-- position for a later startSound; stop(handle) stops and reclaims it;
-- setSoundPlaybackRate(music, 0.5) plays it at half speed, an octave down.
