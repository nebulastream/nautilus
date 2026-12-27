# What nautilus-nir-opt and nautilus-nir-run do with input that is wrong, and with the options that the other tests do
# not use. The tests of the .nir files only see the tools succeed: a nautilus-nir-run whose comparison always held
# would pass all of them.
#   cmake -DOPT=<nautilus-nir-opt> -DRUN=<nautilus-nir-run> -DDATA=<test/data> -DWORK=<directory> -P check_tools.cmake
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# Runs a tool and requires its exit status and a text in its output or its diagnostics.
function(expect what status text)
    execute_process(COMMAND ${ARGN} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc
            WORKING_DIRECTORY ${WORK})
    if (NOT "${rc}" STREQUAL "${status}")
        message(FATAL_ERROR "${what}: expected exit status ${status}, got ${rc}\n${out}${err}")
    endif ()
    # an empty text asks for the status alone: FIND does not find it in an empty output
    string(FIND "${out}${err}" "${text}" pos)
    if (pos EQUAL -1 AND NOT "${text}" STREQUAL "")
        message(FATAL_ERROR "${what}: expected '${text}' in:\n${out}${err}")
    endif ()
endfunction()

set(program "nir 1.0

func export @sdiv : (i64, i64) -> i64 {
^b0(%0: i64, %1: i64):
  %2 = div.s.checked %0, %1 unwind caller
  ret %2
}
")
# The directives that follow the program, and what the tool says about them.
function(run_expect what status text directives)
    file(WRITE ${WORK}/run.nir "${program}${directives}\n")
    expect("nir-run: ${what}" ${status} "${text}" ${RUN} --backend=tbc --option=tbc.mode=interp ${WORK}/run.nir)
endfunction()

# ---- nautilus-nir-run -------------------------------------------------------------------------------------------------
if (RUN)
    run_expect("directives that hold" 0 "3 calls hold" "; run @sdiv(7, 2) = 3\n; run @sdiv(-7, 2) = -3\n; run @sdiv(1, 0) throws ArithmeticException")
    run_expect("no directive" 0 "0 calls hold" "")
    run_expect("a wrong result" 1 "run.nir:9: @sdiv: expected 4, got 3" "; run @sdiv(7, 2) = 3\n; run @sdiv(7, 2) = 4")
    run_expect("a result that differs in the upper half" 1 "expected 4294967299, got 3" "; run @sdiv(3, 1) = 4294967299")
    run_expect("an exception that is not thrown" 1 "expected an exception, got 3" "; run @sdiv(7, 2) throws")
    run_expect("an exception that is not expected" 1 "unexpected ArithmeticException" "; run @sdiv(7, 0) = 0")
    run_expect("an exception of another kind" 1 "expected runtime_error, got ArithmeticException" "; run @sdiv(7, 0) throws runtime_error")
    run_expect("any exception" 0 "1 calls hold" "; run @sdiv(7, 0) throws")
    run_expect("a function that does not exist" 1 "@udiv: no such function" "; run @udiv(7, 2) = 3")
    run_expect("too few arguments" 1 "expected 2 arguments" "; run @sdiv(7) = 3")
    run_expect("too many arguments" 1 "expected 2 arguments" "; run @sdiv(7, 2, 1) = 3")
    run_expect("every failure is reported" 1 "@nothing: no such function" "; run @sdiv(7, 2) = 4\n; run @nothing() = 0")
    run_expect("a directive without a function" 2 "line 8: malformed run directive" "; run sdiv(7, 2) = 3")
    run_expect("a directive without arguments" 2 "malformed run directive" "; run @sdiv = 3")
    run_expect("a directive without a result" 2 "expected '= result' or 'throws'" "; run @sdiv(7, 2) is 3")
    run_expect("a log without a run" 2 "log without a run" "; log 1, 2")
    run_expect("a log that differs" 1 "expected the log [1], got []" "; run @sdiv(7, 2) = 3\n; log 1")

    file(WRITE ${WORK}/invalid.nir "nir 1.0\n\nfunc export @f : () -> i64 {\n^b0:\n  ret\n}\n")
    expect("nir-run: a module that the verifier rejects" 1 "NIR-V" ${RUN} --backend=tbc ${WORK}/invalid.nir)
    file(WRITE ${WORK}/garbage.nir "this is not NIR\n")
    expect("nir-run: text that is not NIR" 1 "NIR-P" ${RUN} --backend=tbc ${WORK}/garbage.nir)
    file(WRITE ${WORK}/run.nir "${program}; run @sdiv(7, 2) = 3\n")
    expect("nir-run: no file" 2 "no input file" ${RUN} --backend=tbc)
    expect("nir-run: a file that does not exist" 2 "cannot read" ${RUN} ${WORK}/missing.nir)
    expect("nir-run: an unknown option" 2 "unknown option --frobnicate" ${RUN} --frobnicate ${WORK}/run.nir)
    expect("nir-run: an option without a value" 2 "--option expects KEY=VALUE" ${RUN} --option=tbc.mode ${WORK}/run.nir)
    expect("nir-run: a backend that does not exist" 2 "no NIR backend \"vax\"" ${RUN} --backend=vax ${WORK}/run.nir)
    expect("nir-run: --help" 0 "usage: nautilus-nir-run" ${RUN} --help)
    expect("nir-run: --dump prints the module" 0 "div.s.checked" ${RUN} --backend=tbc --option=tbc.mode=interp --dump ${WORK}/run.nir)
endif ()

# ---- nautilus-nir-opt -------------------------------------------------------------------------------------------------
set(text ${DATA}/nir-conformance/text/calls.nir)
file(READ ${text} canonical)

expect("nir-opt: --help" 0 "usage: nautilus-nir-opt" ${OPT} --help)
expect("nir-opt: an unknown option" 2 "unknown option --frobnicate" ${OPT} --frobnicate ${text})
expect("nir-opt: a file that does not exist" 2 "cannot read" ${OPT} ${WORK}/missing.nir)
expect("nir-opt: --inspect of text" 2 "--inspect needs a binary image" ${OPT} --inspect ${text})

# standard input, named and by default
foreach (arguments "-" "")
    execute_process(COMMAND ${OPT} ${arguments} INPUT_FILE ${text} OUTPUT_VARIABLE out ERROR_VARIABLE err
            RESULT_VARIABLE rc)
    if (NOT rc EQUAL 0 OR NOT out STREQUAL canonical)
        message(FATAL_ERROR "nir-opt: standard input ('${arguments}'): status ${rc}\n${out}${err}")
    endif ()
endforeach ()

# --verify-only prints nothing
execute_process(COMMAND ${OPT} --verify-only ${text} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if (NOT rc EQUAL 0 OR NOT "${out}${err}" STREQUAL "")
    message(FATAL_ERROR "nir-opt: --verify-only: status ${rc}, output:\n${out}${err}")
endif ()

# a module that parses and does not verify: an error, but for --no-verify
file(WRITE ${WORK}/invalid.nir "nir 1.0\n\nfunc export @f : () -> i64 {\n^b0:\n  ret\n}\n")
expect("nir-opt: a module that the verifier rejects" 1 "NIR-V" ${OPT} ${WORK}/invalid.nir)
expect("nir-opt: --verify-only of a module that the verifier rejects" 1 "NIR-V" ${OPT} --verify-only ${WORK}/invalid.nir)
expect("nir-opt: --no-verify" 0 "func export @f" ${OPT} --no-verify ${WORK}/invalid.nir)

# text to an image and back: the image prints as the text it was made of
expect("nir-opt: --image" 0 "" ${OPT} --image=${WORK}/calls.bin ${text})
execute_process(COMMAND ${OPT} ${WORK}/calls.bin OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
if (NOT rc EQUAL 0 OR NOT out STREQUAL canonical)
    message(FATAL_ERROR "nir-opt: an image does not print as its text: status ${rc}\n${out}${err}")
endif ()
# the image and the text are the same module, so they have the same hash
execute_process(COMMAND ${OPT} --hash --verify-only ${WORK}/calls.bin OUTPUT_VARIABLE hashOfImage RESULT_VARIABLE rc1)
execute_process(COMMAND ${OPT} --hash --verify-only ${text} OUTPUT_VARIABLE hashOfText RESULT_VARIABLE rc2)
if (NOT rc1 EQUAL 0 OR NOT rc2 EQUAL 0 OR NOT hashOfImage STREQUAL hashOfText OR NOT hashOfText MATCHES "^[0-9a-f]+\n$")
    message(FATAL_ERROR "nir-opt: the hashes of an image and its text differ: '${hashOfImage}' '${hashOfText}'")
endif ()
expect("nir-opt: --inspect" 0 "section" ${OPT} --inspect ${WORK}/calls.bin)
expect("nir-opt: --inspect=hex" 0 "section" ${OPT} --inspect=hex ${WORK}/calls.bin)
expect("nir-opt: an image that cannot be written" 2 "cannot write" ${OPT} --image=${WORK}/no/such/directory/x.bin ${text})

# damaged images: a diagnostic of the loader, and an inspection that still describes what is there
file(GLOB invalidImages ${DATA}/nir-conformance/images/invalid/*.bin)
list(LENGTH invalidImages count)
if (count EQUAL 0)
    message(FATAL_ERROR "no invalid images in ${DATA}/nir-conformance/images/invalid")
endif ()
foreach (image ${invalidImages})
    if (image MATCHES "l001_magic")
        # without the magic number the file is read as text
        expect("nir-opt: ${image}" 1 "NIR-P" ${OPT} ${image})
        expect("nir-opt: --inspect of ${image}" 2 "--inspect needs a binary image" ${OPT} --inspect ${image})
        continue()
    elseif (image MATCHES "l016_pre_ssa")
        # the tool reads modules before SSA
        expect("nir-opt: ${image}" 0 "func" ${OPT} ${image})
    else ()
        expect("nir-opt: ${image}" 1 "NIR-L" ${OPT} ${image})
    endif ()
    execute_process(COMMAND ${OPT} --inspect=hex ${image} OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
    if (NOT rc EQUAL 0 OR out STREQUAL "")
        message(FATAL_ERROR "nir-opt: --inspect=hex of ${image}: status ${rc}\n${out}${err}")
    endif ()
endforeach ()
