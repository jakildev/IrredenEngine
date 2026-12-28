-- audio_playback demo — drives the IRAudio file-playback substrate from Lua:
-- a looping track, a one-shot blip, the bus levels, and a small panel whose
-- buttons and keys run the same three actions. File paths resolve from the exe
-- runtime dir (the engine chdir's there at init), so the demo's data/audio/*.wav
-- assets live at "data/audio/...".
--
-- If no playback device comes up (e.g. a headless CI box), every IRAudio call
-- is a silent no-op, the play* / prepare calls return 0, and the position
-- queries return nil.

-- Master and per-bus mix levels. The audio API has no getters, so the settings
-- rows read these.
local masterVolume = 0.8
local musicVolume = 0.6
local uiVolume = 0.9
IRAudio.setMasterVolume(masterVolume)
IRAudio.setBusVolume(IRAudio.Bus.MUSIC, musicVolume)
IRAudio.setBusVolume(IRAudio.Bus.UI, uiVolume)

IRSettings.registerFloat("Master volume", 0, 1, function()
    return masterVolume
end, function(value)
    masterVolume = value
    IRAudio.setMasterVolume(value)
end, "Loudness of everything the demo plays")
IRSettings.registerFloat("Music volume", 0, 1, function()
    return musicVolume
end, function(value)
    musicVolume = value
    IRAudio.setBusVolume(IRAudio.Bus.MUSIC, value)
end, "Loudness of the looping music")
IRSettings.registerFloat("UI volume", 0, 1, function()
    return uiVolume
end, function(value)
    uiVolume = value
    IRAudio.setBusVolume(IRAudio.Bus.UI, value)
end, "Loudness of the one-shot blip")

local kMusicFile = "loop.wav"
local kFadeInMs = 1000
local kFadeOutMs = 1500

-- Streamed, looping background music on the Music bus: loaded and held at
-- position 0, then started, swelling in.
local music = 0
local fadedOut = false
local function startMusic()
    music = IRAudio.prepareMusic("data/audio/" .. kMusicFile, 0.7, true)
    fadedOut = false
    IRAudio.fadeIn(music, kFadeInMs)
    IRAudio.startSound(music)
end

startMusic()
local hasDevice = music ~= 0
print(string.format(
    "audio_demo: prepared music handle=%d duration=%s playing=%s",
    music,
    tostring(IRAudio.soundDuration(music)),
    tostring(IRAudio.isSoundPlaying(music))
))

-- A one-shot blip, decoded into memory and played on the UI bus.
local function playBlip()
    return IRAudio.playSound("data/audio/blip.wav", IRAudio.Bus.UI, 1.0, false)
end
local blip = playBlip()
print(string.format("audio_demo: music handle=%d, blip handle=%d", music, blip))

-- A paused sound holds its position, so starting it again resumes it. A faded
-- track is not resumed; the fade action starts a new one.
local function togglePause()
    if fadedOut then
        return
    end
    if IRAudio.isSoundPlaying(music) then
        IRAudio.pauseSound(music)
    else
        IRAudio.startSound(music)
    end
end

-- fadeOut ends in a stopped sound, so bringing the track back prepares a new
-- one. stop() reclaims the old handle first, whether its ramp is running or done.
local function toggleFade()
    if fadedOut then
        IRAudio.stop(music)
        startMusic()
    else
        IRAudio.fadeOut(music, kFadeOutMs)
        fadedOut = true
    end
end

-- Each control is a named action: the key, the button, its hover help and the
-- help panel all read this one registration.
IRCommand.registerAction{
    id = "audio.play_blip",
    label = "Play blip",
    section = "AUDIO",
    description = "Play the one-shot blip on the UI bus",
    keys = { "B" },
    run = playBlip,
}
IRCommand.registerAction{
    id = "audio.pause_music",
    label = "Pause music",
    section = "AUDIO",
    description = "Pause the music loop, or resume it from the same position",
    keys = { "P" },
    run = togglePause,
}
IRCommand.registerAction{
    id = "audio.fade_music",
    label = "Fade music",
    section = "AUDIO",
    description = "Fade the music out over 1.5 s and stop it, or prepare it again and fade it in",
    keys = { "F" },
    run = toggleFade,
}

-- The panel sits below the cube, clear of the help panel and the perf HUD.
IRGui.makePanel(141, 530, 360, 110, "Audio")
local statusLabel = IRGui.makeLabel(153, 562, "")
local statusRegion = IRGui.makeHitRegion(149, 556, 344, 24, {})
IRGui.setHelp(statusRegion, "The music track and where playback is")

local function addButton(x, label, actionId)
    local button = IRGui.makeButton(x, 596, 104, 30, label, function()
        IRCommand.invokeAction(actionId)
    end)
    IRGui.bindAction(button, actionId)
end
addButton(153, "Blip", "audio.play_blip")
addButton(269, "Pause", "audio.pause_music")
addButton(385, "Fade", "audio.fade_music")

IRGui.setSceneHelp("A voxel cube. The demo is in the sound.")

local function statusText()
    if not hasDevice then
        return "No audio device: the calls run and nothing plays"
    end
    local playing = IRAudio.isSoundPlaying(music)
    local position = IRAudio.soundPosition(music)
    if position == nil or (fadedOut and not playing) then
        return kMusicFile .. "  stopped"
    end
    local state = "paused"
    if fadedOut then
        state = "fading out"
    elseif playing then
        state = "playing"
    end
    return string.format(
        "%s  %.1f / %.1f s  %s",
        kMusicFile,
        position,
        IRAudio.soundDuration(music) or 0,
        state
    )
end

-- Refreshes the status line, and logs the position once a few frames after the
-- start: a timeline that follows the music reads its frame from the music's
-- position, not from a count of UPDATE ticks.
local kProbeFrame = 20
local C_Status = IRComponent.register("AudioDemoStatus", { frame = 0 })
IREntity.singleton(C_Status)
local frame = 0
local shownStatus = ""
IRSystem.appendSystem(IRTime.UPDATE, IRSystem.registerSystem({
    name = "AudioDemoStatus",
    components = { C_Status },
    tick = function(arch)
        frame = frame + 1
        if frame == kProbeFrame then
            print(string.format(
                "audio_demo: music position=%s after %d frames",
                tostring(IRAudio.soundPosition(music)),
                frame
            ))
        end
        local text = statusText()
        if text ~= shownStatus then
            shownStatus = text
            IRGui.setLabelText(statusLabel, text)
        end
    end,
}))
