#!/bin/bash
# Turn step outcomes into job outputs and a warning, so continue-on-error hides nothing.
# Usage: outcomes.sh name=outcome...   (an outcome: success, failure, cancelled or skipped)
set -euo pipefail

for pair in "$@"; do
    name=${pair%%=*}
    outcome=${pair#*=}
    case "$outcome" in
        success) value=pass ;;
        failure) value=fail ;;
        *)       value="not run" ;;
    esac
    echo "$name=$value" >> "$GITHUB_OUTPUT"
    echo "- $name: $value" >> "$GITHUB_STEP_SUMMARY"
    if [ "$value" != pass ]; then
        echo "::warning title=$GITHUB_JOB::$name: $value (this job does not fail the run)"
    fi
done
