IRRun.expect("first-frame-check")

function runVerdictOnFirstFrame()
    IRRun.pass("first-frame-check")
    IRRun.finish()
end

IRRun.fail("failure during script load")
