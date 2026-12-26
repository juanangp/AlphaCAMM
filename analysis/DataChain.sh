#!/bin/bash
# Analysis of the data of AlphaCAMM (FEMDAQ files Run<run>_<tag>_AlphaCAMM_<type>_<subrun>.root, zero
# suppressed by the DAQ), run by run, with the configurations of this repository:
#   1. each file: Analysis.yaml (R<run>_<subrun>_ANA_<tag>_AlphaCAMM_<type>.root), in the folder of its run
#      (<output dir>/<run>), several files at a time; a file already processed is skipped (a marker
#      <output>.done is written when its restManager ends without error), so the script can be launched again
#      after a stop;
#   2. a dataset per run (datasets/DataSet.yaml, Dataset_Run<run>_Uncorrected.root in <output dir>/datasets),
#      the fall of the gain in time corrected (datasets/TimeCorrection.yaml, Dataset_Run<run>.root with
#      timeCorrection_Energy; without it, a copy of the dataset, if the correction fails), then the summary
#      of the runs (datasets/DataChainSummary.C: alphas from the cathode side and from the readout
#      side, their rates, spectra, origins and rates in time; table in logs/summary.log,
#      DataChainSummary.pdf).
# Usage, from any folder (rest-for-physics-toolkit set up, e.g. source <install>/thisREST.sh):
#   AlphaCAMM/analysis/DataChain.sh <data dir> <output dir> <runs> [jobs]
#   e.g. AlphaCAMM/analysis/DataChain.sh /data/alphacamm /scratch/alphacamm "49 51-52" 16 2>&1 | tee chain.log
# runs: the runs to analyse, separated by spaces, each a run or a range first-last (both included), e.g.
#   "49 51-52"; a run without files in the data dir is warned and skipped.
# jobs: restManager processes at a time in step 1 (8 by default).
# Environment variables (optional):
#   STEP: all (default), files (step 1 only) or datasets (step 2 only);
#   ANALYSIS_OPTIONS: options of Analysis.yaml, e.g. "--set threshold=20";
#   GAIN_MAP: the gain map of the readout applied to the hits (gainMap of Analysis.yaml), by default
#     gainmap/GainMap_Run76.root of this folder;
#   DRY_RUN=1: the commands are written (with the folder where each one runs), not launched; nothing is
#     created, and the files already processed (.done) are skipped as in a real launch.
# Needs bash 4.3 or later (wait -n).

usage="Usage: DataChain.sh <data dir> <output dir> <runs, e.g. \"49 51-52\"> [jobs]"
dataDir=${1:?$usage}
outputDir=${2:?$usage}
runList=${3:?$usage}
jobs=${4:-8}
step=${STEP:-all}
dryRun=${DRY_RUN:-0}

config=$(realpath "${BASH_SOURCE[0]%/*}")
dataDir=$(realpath -m "$dataDir")
outputDir=$(realpath -m "$outputDir")
logs=$outputDir/logs
readoutFile=$(realpath -m "$config/../readouts/AlphaCAMM.root")
gainMapFile=$(realpath -m "${GAIN_MAP:-$config/gainmap/GainMap_Run76.root}")

# The files of AlphaCAMM of a run (the experiment in the name: the folder may have those of other detectors)
filePattern="_*_AlphaCAMM_*_[0-9][0-9][0-9].root"

# The runs given: each a number or a range first-last (checked before anything is created)
runs=""
for item in $runList; do
    if [[ $item =~ ^([0-9]+)-([0-9]+)$ ]]; then
        for ((run = 10#${BASH_REMATCH[1]}; run <= 10#${BASH_REMATCH[2]}; run++)); do runs+="$run "; done
    elif [[ $item =~ ^[0-9]+$ ]]; then
        runs+="$((10#$item)) "
    else
        echo "Wrong run '$item': a number or a range first-last"
        exit 1
    fi
done
# Only the runs with files in the data dir
withFiles=""
for run in $runs; do
    printf -v run5 "%05d" "$run"
    files=("$dataDir"/Run"${run5}"$filePattern)
    if [ -f "${files[0]}" ]; then
        withFiles+="$run "
    else
        echo "# No files of the run $run in $dataDir: skipped"
    fi
done
runs=$withFiles
if [ -z "$runs" ]; then
    echo "No files of the runs $runList in $dataDir"
    exit 1
fi
echo "# Runs: $runs"

if [ "$step" != "datasets" ] && [ ! -f "$gainMapFile" ]; then
    echo "No gain map $gainMapFile (GAIN_MAP)"
    exit 1
fi
echo "# Gain map: $gainMapFile"

if [ "$dryRun" = "1" ]; then
    echo "# Dry run: the commands are not launched"
else
    mkdir -p "$logs" "$outputDir/datasets"
    if ! restManager --version 2>&1 | grep -q "rest-for-physics-toolkit"; then
        echo "restManager is not that of rest-for-physics-toolkit (source <install>/thisREST.sh)"
        exit 1
    fi
fi

# A command with its output to a log (and to the screen unless quiet), or written with DRY_RUN=1:
#   execute <log> <quiet: 0 or 1> <command> [arguments]; returns the exit status of the command
execute() {
    local log=$1 quiet=$2
    shift 2
    if [ "$dryRun" = "1" ]; then
        printf '%q ' "$@"
        printf '2>&1 | tee %q\n' "$log"
        return 0
    fi
    if [ "$quiet" = "1" ]; then
        "$@" 2>&1 | tee "$log" >/dev/null
    else
        "$@" 2>&1 | tee "$log"
    fi
    return "${PIPESTATUS[0]}"
}

# Changes to a folder (written with DRY_RUN=1)
changeTo() {
    [ "$dryRun" = "1" ] && printf 'cd %q\n' "$1"
    [ "$dryRun" = "1" ] || cd "$1"
}

# Step 1: a file of the DAQ through Analysis.yaml, in the folder of its run; the output of restManager only
# to its log (several at a time), the screen says when each one starts and ends (follow one with tail -f
# <log>)
processFile() {
    local file=$1 folder=$2
    local base=${file##*/}
    base=${base%.root}
    # Run00052_OpenLoopRings_AlphaCAMM_Background_001: run 00052, subrun 001,
    # OpenLoopRings_AlphaCAMM_Background
    local run=${base:3:5}
    local subrun=${base##*_}
    local middle=${base:9}
    middle=${middle%_*}
    local ana=$folder/R${run}_${subrun}_ANA_${middle}.root
    changeTo "$folder" || return 1
    if [ ! -f "$ana.done" ]; then
        [ "$dryRun" = "1" ] || echo "Start Analysis $base (log $logs/${base}_ANA.log)"
        # The output named here as in Analysis.yaml (also with versions of rest-for-physics-toolkit that do
        # not read a run type with "_", 241Am_Calibration, from the input name); the readout and the gain
        # map by their absolute paths (restManager runs in the folder of the run)
        if execute "$logs/${base}_ANA.log" 1 restManager --c "$config/Analysis.yaml" --i "$file" \
            --o "$ana" --set readoutFile="$readoutFile" --set gainMap="$gainMapFile" $ANALYSIS_OPTIONS; then
            [ "$dryRun" = "1" ] || [ ! -f "$ana" ] || touch "$ana.done"
        else
            echo "FAILED Analysis: $file (log $logs/${base}_ANA.log)"
        fi
    fi
    [ "$dryRun" = "1" ] || echo "Done $base"
}

if [ "$step" = "all" ] || [ "$step" = "files" ]; then
    running=0
    for run in $runs; do
        folder=$outputDir/$run
        if [ "$dryRun" = "1" ]; then
            printf 'mkdir -p %q\n' "$folder"
        else
            mkdir -p "$folder"
        fi
        printf -v run5 "%05d" "$run"
        found=0
        for file in "$dataDir"/Run"${run5}"$filePattern; do
            [ -f "$file" ] || continue
            found=1
            if [ "$dryRun" = "1" ]; then
                processFile "$file" "$folder"
                continue
            fi
            processFile "$file" "$folder" &
            running=$((running + 1))
            if [ "$running" -ge "$jobs" ]; then
                wait -n
                running=$((running - 1))
            fi
        done
        [ "$found" -eq 1 ] || echo "# No files of the run $run in $dataDir"
    done
    wait
fi

# Step 2: a dataset per run, its gain corrected in time, then the summary of the runs
if [ "$step" = "all" ] || [ "$step" = "datasets" ]; then
    changeTo "$outputDir/datasets" || exit 1
    datasetRuns=""
    for run in $runs; do
        uncorrected=Dataset_Run${run}_Uncorrected.root
        # Without its dataset the run is left out, also of the summary (not taken from an older dataset)
        if ! execute "$logs/dataset_Run$run.log" 0 restManager --c "$config/datasets/DataSet.yaml" \
            --i "$outputDir/$run/R*_ANA_*.root" --o "$uncorrected"; then
            echo "FAILED dataset of the run $run (log $logs/dataset_Run$run.log): left out of the summary"
            continue
        fi
        datasetRuns+="$run "
        # Dataset_Run<run>.root (the tag of inputFormat in TimeCorrection.yaml); without the correction (e.g.
        # a run without the line of Rn222) the summary takes tckLineAna_Energy
        if ! execute "$logs/timeCorrection_Run$run.log" 0 \
            restManager --c "$config/datasets/TimeCorrection.yaml" --i "$uncorrected"; then
            echo "FAILED time correction of the run $run (log $logs/timeCorrection_Run$run.log):" \
                "Dataset_Run$run.root without it"
            cp "$uncorrected" "Dataset_Run$run.root"
        fi
    done
    if [ -z "$datasetRuns" ]; then
        echo "No dataset of the runs $runs"
        exit 1
    fi
    # Summary of the runs: table and DataChainSummary.pdf (datasets/DataChainSummary.C)
    execute "$logs/summary.log" 0 restRoot -l -b -q -e \
        ".x $config/datasets/DataChainSummary.C+(\".\", \"${datasetRuns% }\")"
    [ "$dryRun" = "1" ] || echo "Datasets and DataChainSummary.pdf in $outputDir/datasets"
fi
