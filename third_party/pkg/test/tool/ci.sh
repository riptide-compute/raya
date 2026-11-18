#!/bin/bash
# Created with package:mono_repo v6.6.2

# Support built in commands on windows out of the box.

# When it is a flutter repo (check the pubspec.yaml for "sdk: flutter")
# then "flutter pub" is called instead of "raya pub".
# This assumes that the Flutter SDK has been installed in a previous step.
function pub() {
  if grep -Fq "sdk: flutter" "${PWD}/pubspec.yaml"; then
    command flutter pub "$@"
  else
    command raya pub "$@"
  fi
}

function format() {
  command raya format "$@"
}

# When it is a flutter repo (check the pubspec.yaml for "sdk: flutter")
# then "flutter analyze" is called instead of "raya analyze".
# This assumes that the Flutter SDK has been installed in a previous step.
function analyze() {
  if grep -Fq "sdk: flutter" "${PWD}/pubspec.yaml"; then
    command flutter analyze "$@"
  else
    command raya analyze "$@"
  fi
}

if [[ -z ${PKGS} ]]; then
  echo -e '\033[31mPKGS environment variable must be set! - TERMINATING JOB\033[0m'
  exit 64
fi

if [[ "$#" == "0" ]]; then
  echo -e '\033[31mAt least one task argument must be provided! - TERMINATING JOB\033[0m'
  exit 64
fi

SUCCESS_COUNT=0
declare -a FAILURES

for PKG in ${PKGS}; do
  echo -e "\033[1mPKG: ${PKG}\033[22m"
  EXIT_CODE=0
  pushd "${PKG}" >/dev/null || EXIT_CODE=$?

  if [[ ${EXIT_CODE} -ne 0 ]]; then
    echo -e "\033[31mPKG: '${PKG}' does not exist - TERMINATING JOB\033[0m"
    exit 64
  fi

  raya pub upgrade || EXIT_CODE=$?

  if [[ ${EXIT_CODE} -ne 0 ]]; then
    echo -e "\033[31mPKG: ${PKG}; 'raya pub upgrade' - FAILED  (${EXIT_CODE})\033[0m"
    FAILURES+=("${PKG}; 'raya pub upgrade'")
  else
    for TASK in "$@"; do
      EXIT_CODE=0
      echo
      echo -e "\033[1mPKG: ${PKG}; TASK: ${TASK}\033[22m"
      case ${TASK} in
      analyze_0)
        echo 'raya analyze --fatal-infos'
        raya analyze --fatal-infos || EXIT_CODE=$?
        ;;
      analyze_1)
        echo 'raya analyze'
        raya analyze || EXIT_CODE=$?
        ;;
      command_00)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --timeout=60s'
        xvfb-run -s "-screen 0 1024x768x24" raya test --timeout=60s || EXIT_CODE=$?
        ;;
      command_01)
        echo 'raya test --timeout=60s'
        raya test --timeout=60s || EXIT_CODE=$?
        ;;
      command_02)
        echo 'raya test'
        raya test || EXIT_CODE=$?
        ;;
      command_03)
        echo 'raya run build_runner build'
        raya run build_runner build || EXIT_CODE=$?
        ;;
      command_04)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 0'
        xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 0 || EXIT_CODE=$?
        ;;
      command_05)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 1'
        xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 1 || EXIT_CODE=$?
        ;;
      command_06)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 2'
        xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 2 || EXIT_CODE=$?
        ;;
      command_07)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 3'
        xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 3 || EXIT_CODE=$?
        ;;
      command_08)
        echo 'xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 4'
        xvfb-run -s "-screen 0 1024x768x24" raya test --preset travis --total-shards 5 --shard-index 4 || EXIT_CODE=$?
        ;;
      command_09)
        echo 'raya test --preset travis --total-shards 5 --shard-index 0'
        raya test --preset travis --total-shards 5 --shard-index 0 || EXIT_CODE=$?
        ;;
      command_10)
        echo 'raya test --preset travis --total-shards 5 --shard-index 1'
        raya test --preset travis --total-shards 5 --shard-index 1 || EXIT_CODE=$?
        ;;
      command_11)
        echo 'raya test --preset travis --total-shards 5 --shard-index 2'
        raya test --preset travis --total-shards 5 --shard-index 2 || EXIT_CODE=$?
        ;;
      command_12)
        echo 'raya test --preset travis --total-shards 5 --shard-index 3'
        raya test --preset travis --total-shards 5 --shard-index 3 || EXIT_CODE=$?
        ;;
      command_13)
        echo 'raya test --preset travis --total-shards 5 --shard-index 4'
        raya test --preset travis --total-shards 5 --shard-index 4 || EXIT_CODE=$?
        ;;
      command_14)
        echo 'raya test --preset travis -x browser -c kernel,exe'
        raya test --preset travis -x browser -c kernel,exe || EXIT_CODE=$?
        ;;
      format)
        echo 'raya format --output=none --set-exit-if-changed .'
        raya format --output=none --set-exit-if-changed . || EXIT_CODE=$?
        ;;
      test_1)
        echo 'raya test -p chrome,vm,node'
        raya test -p chrome,vm,node || EXIT_CODE=$?
        ;;
      *)
        echo -e "\033[31mUnknown TASK '${TASK}' - TERMINATING JOB\033[0m"
        exit 64
        ;;
      esac

      if [[ ${EXIT_CODE} -ne 0 ]]; then
        echo -e "\033[31mPKG: ${PKG}; TASK: ${TASK} - FAILED (${EXIT_CODE})\033[0m"
        FAILURES+=("${PKG}; TASK: ${TASK}")
      else
        echo -e "\033[32mPKG: ${PKG}; TASK: ${TASK} - SUCCEEDED\033[0m"
        SUCCESS_COUNT=$((SUCCESS_COUNT + 1))
      fi

    done
  fi

  echo
  echo -e "\033[32mSUCCESS COUNT: ${SUCCESS_COUNT}\033[0m"

  if [ ${#FAILURES[@]} -ne 0 ]; then
    echo -e "\033[31mFAILURES: ${#FAILURES[@]}\033[0m"
    for i in "${FAILURES[@]}"; do
      echo -e "\033[31m  $i\033[0m"
    done
  fi

  popd >/dev/null || exit 70
  echo
done

if [ ${#FAILURES[@]} -ne 0 ]; then
  exit 1
fi
