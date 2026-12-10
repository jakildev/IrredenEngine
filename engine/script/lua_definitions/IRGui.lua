---@meta

IRGui = {}

IRGui.LayoutKind = {}

---@type integer
IRGui.LayoutKind.OFFSCREEN = nil

---@type integer
IRGui.LayoutKind.OUTSIDE_PARENT = nil

---@type integer
IRGui.LayoutKind.OVERLAP = nil

---@type integer
IRGui.LayoutKind.TEXT_CLIPPED = nil

---@type integer
IRGui.LayoutKind.TEXT_OVER_WIDGET = nil

function IRGui.actionHint(...) end

function IRGui.bindAction(...) end

function IRGui.checkboxState(...) end

function IRGui.clearHotkey(...) end

function IRGui.colorSwatchColor(...) end

function IRGui.colorSwatchSelected(...) end

function IRGui.destroyWidget(...) end

function IRGui.drawDisc(...) end

function IRGui.drawLine(...) end

function IRGui.dropdownSelected(...) end

function IRGui.dropdownStrip(...) end

function IRGui.fillRect(...) end

function IRGui.focus(...) end

function IRGui.glyphStep(...) end

function IRGui.hintsVisible(...) end

function IRGui.imageError(...) end

function IRGui.isDropdownOpen(...) end

function IRGui.isHovered(...) end

function IRGui.isPressed(...) end

function IRGui.isVisible(...) end

function IRGui.layoutReport(...) end

function IRGui.listSelected(...) end

function IRGui.makeButton(...) end

function IRGui.makeCheckbox(...) end

function IRGui.makeColorSwatch(...) end

function IRGui.makeDropdown(...) end

function IRGui.makeHitRegion(...) end

function IRGui.makeImage(...) end

function IRGui.makeLabel(...) end

function IRGui.makeList(...) end

function IRGui.makeNumberField(...) end

function IRGui.makePanel(...) end

function IRGui.makeSlider(...) end

function IRGui.makeTextInput(...) end

function IRGui.numberFieldValue(...) end

function IRGui.setCheckboxState(...) end

function IRGui.setColorSwatchColor(...) end

function IRGui.setColorSwatchSelected(...) end

function IRGui.setCoversBelow(...) end

function IRGui.setDisabled(...) end

function IRGui.setDropdownItems(...) end

function IRGui.setDropdownOpen(...) end

function IRGui.setDropdownSelected(...) end

function IRGui.setHotkey(...) end

function IRGui.setImagePath(...) end

function IRGui.setLabelText(...) end

function IRGui.setListItems(...) end

function IRGui.setListSelected(...) end

function IRGui.setNumberFieldValue(...) end

function IRGui.setSliderValue(...) end

function IRGui.setTextInputValue(...) end

function IRGui.setVisible(...) end

function IRGui.sliderValue(...) end

function IRGui.textInputValue(...) end

function IRGui.wasClicked(...) end
