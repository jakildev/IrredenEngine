---@meta

IRAudio = {}

IRAudio.Bus = {}

---@type integer
IRAudio.Bus.ABILITY = nil

---@type integer
IRAudio.Bus.CREATURE = nil

---@type integer
IRAudio.Bus.ENVIRONMENT = nil

---@type integer
IRAudio.Bus.MUSIC = nil

---@type integer
IRAudio.Bus.UI = nil

IRAudio.MidiStatus = {}

---@type integer
IRAudio.MidiStatus.CHANNEL_PRESSURE = nil

---@type integer
IRAudio.MidiStatus.CONTINUE = nil

---@type integer
IRAudio.MidiStatus.CONTROL_CHANGE = nil

---@type integer
IRAudio.MidiStatus.NOTE_OFF = nil

---@type integer
IRAudio.MidiStatus.NOTE_ON = nil

---@type integer
IRAudio.MidiStatus.PITCH_BEND = nil

---@type integer
IRAudio.MidiStatus.POLYPHONIC_KEY_PRESSURE = nil

---@type integer
IRAudio.MidiStatus.PROGRAM_CHANGE = nil

---@type integer
IRAudio.MidiStatus.START = nil

---@type integer
IRAudio.MidiStatus.STOP = nil

---@type integer
IRAudio.MidiStatus.TIMING_CLOCK = nil

function IRAudio.armAudioInput(...) end

function IRAudio.audioInputLevels(...) end

function IRAudio.clearMidiObserver(...) end

function IRAudio.disarmAudioInput(...) end

function IRAudio.fadeIn(...) end

function IRAudio.fadeOut(...) end

function IRAudio.isInputMonitorEnabled(...) end

function IRAudio.isMidiClockRunning(...) end

function IRAudio.isSoundPlaying(...) end

function IRAudio.midiClockPulses(...) end

function IRAudio.noteSpacing(...) end

function IRAudio.onMidiSent(...) end

function IRAudio.pauseSound(...) end

function IRAudio.playMusic(...) end

function IRAudio.playSound(...) end

function IRAudio.playSoundAt(...) end

function IRAudio.prepareMusic(...) end

function IRAudio.seekSound(...) end

function IRAudio.setBusVolume(...) end

function IRAudio.setInputMonitorEnabled(...) end

function IRAudio.setListenerPosition(...) end

function IRAudio.setMasterVolume(...) end

function IRAudio.setMidiClockBpm(...) end

function IRAudio.setNoteSpacing(...) end

function IRAudio.setSoundVolume(...) end

function IRAudio.soundDuration(...) end

function IRAudio.soundPosition(...) end

function IRAudio.startMidiClock(...) end

function IRAudio.startSound(...) end

function IRAudio.stop(...) end

function IRAudio.stopMidiClock(...) end
