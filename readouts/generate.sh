#!/bin/bash
# Generates the readout files of this project in this directory (committed), from any directory, with
# rest-for-physics-toolkit in the environment (its thisREST.sh sourced):
#   <repository>/readouts/generate.sh 2>&1 | tee readouts.log
# - <name>.root: all the readouts of each <name>.yaml of this directory (every readout section),
#   generated with REST_Detector_GenerateReadouts from this directory (the decoding files and the GDML of a
#   TRestGDMLReadout are relative to it), with the overlaps checked; decoding "nominal_decoding".
# - <readout name>_fibres.xml: for a fibre readout, the placements of its fibres, an entity of the GDML of
#   the simulation (TRestFibreReadout::WriteGDMLPlacements).
set -euo pipefail

cd "$(dirname "$0")"
for yaml in *.yaml; do
    name=$(basename "$yaml" .yaml)
    echo "== $name"
    # -e and gSystem->Exit: the exit code is the value of the macro (a bare call is not run by restRoot)
    call="REST_Detector_GenerateReadouts(\"$yaml\", \"$name.root\", \"nominal_decoding\", true)"
    restRoot -b -q -e "gSystem->Exit($call);"
done
ls -l
