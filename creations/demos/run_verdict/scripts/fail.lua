IRRun.expect("first-frame-check")

function runVerdictOnFirstFrame()
    IRRun.pass("first-frame-check")
    IRRun.fail("scripted failure")
end
