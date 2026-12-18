#!/usr/bin/env bash
# End-to-end contract for MAKO CLI language selection and command dispatch.
set -euo pipefail

cli=${1:?mako-cli path is required}
missing_config=/tmp/mako-cli-i18n-missing-config.toml

fail() {
    printf 'mako-cli i18n contract failed: %s\n' "$*" >&2
    exit 1
}

run_failure() {
    set +e
    command_output="$("$@" 2>&1)"
    command_status=$?
    set -e
    [[ $command_status -eq 1 ]] || fail "unexpected status $command_status: $command_output"
}

run_failure "$cli" validate --config "$missing_config"
[[ $command_output == 'Validation failed: configuration file does not exist' ]] ||
    fail "English validation output changed: $command_output"

while IFS='|' read -r language expected; do
    run_failure "$cli" --lang "$language" validate --config "$missing_config"
    [[ $command_output == "$expected" ]] ||
        fail "$language validation output changed: $command_output"
done <<'MESSAGES'
en|Validation failed: configuration file does not exist
pt-BR|Falha na validação: arquivo de configuração não existe
pt-PT|Falha na validação: ficheiro de configuração não existe
es|Falló la validación: el archivo de configuración no existe
ko|검증 실패: 설정 파일을 찾을 수 없습니다
ja|検証失敗：設定ファイルが見つかりません
uk|Помилка перевірки: файл конфігурації не знайдено
zh|验证失败：找不到配置文件
zh-TW|驗證失敗：找不到設定檔
de|Validierung fehlgeschlagen: Konfigurationsdatei nicht gefunden
ru|Ошибка проверки: файл конфигурации не найден
tr|Doğrulama başarısız: yapılandırma dosyası bulunamadı
MESSAGES

run_failure "$cli" --lang=zh-TW benchmark --flow 0.1
[[ $command_output == '錯誤：光流縮放必須介於 0.25 與 1.0 之間' ]] ||
    fail "Traditional Chinese benchmark message changed: $command_output"

run_failure "$cli" --lang zh-TW debug --multiplier 1 .
[[ $command_output == '錯誤：倍率至少為 2' ]] ||
    fail "Traditional Chinese debug message changed: $command_output"

run_failure "$cli" --lang=tr benchmark --flow 0.1
[[ $command_output == 'Hata: Akış ölçeği 0.25 ile 1.0 arasında olmalıdır' ]] ||
    fail "Turkish benchmark message changed: $command_output"

run_failure "$cli" --lang tr debug --multiplier 1 .
[[ $command_output == 'Hata: Çarpan en az 2 olmalıdır' ]] ||
    fail "Turkish debug message changed: $command_output"

# The Decky contract checks the same Qt metadata against Steam's language list.
qt_catalog="$(dirname "${BASH_SOURCE[0]}")/../../mako-ui/rsc/i18n/translations.json"
expected_languages=$(python3 -c '
import json, sys
with open(sys.argv[1], encoding="utf-8") as catalog:
    print(", ".join(entry["code"] for entry in json.load(catalog)["languages"]))
' "$qt_catalog")

run_failure "$cli" --lang invalid validate
[[ $command_output == *"unsupported language 'invalid'; expected $expected_languages"$'\n'* ]] ||
    fail "invalid language did not report the UI languages: $command_output"

run_failure "$cli" --lang
[[ $command_output == *"--lang requires $expected_languages"$'\n'* ]] ||
    fail "missing language did not report the UI languages: $command_output"

help_output="$("$cli" --help 2>&1)" || fail "--help failed: $help_output"
[[ $help_output == *"Output language: $expected_languages"$'\n'* ]] ||
    fail "CLI and Qt advertise different languages"
[[ $help_output == *'quality-regression'* ]] ||
    fail "MAKO quality-regression command disappeared from help"
[[ $help_output == *'inspect-dll'* ]] ||
    fail "MAKO inspect-dll command disappeared from help"
[[ $help_output == *'spatial-quality-regression'* ]] ||
    fail "MAKO spatial-quality-regression command disappeared from help"
[[ $help_output == *'combined-quality-regression'* ]] ||
    fail "MAKO combined-quality-regression command disappeared from help"
[[ $help_output == *'spatial-profile'* ]] ||
    fail "MAKO spatial-profile command disappeared from help"
[[ $help_output == *'synchronization-validation-canary'* ]] ||
    fail "MAKO synchronization-validation-canary command disappeared from help"
[[ $help_output == *'--width <INT>'* && $help_output == *'--height <INT>'* ]] ||
    fail "MAKO exact-resolution options disappeared from help"

run_failure "$cli" quality-regression --scene unknown-scene
[[ $command_output == 'error: unknown quality scene: unknown-scene' ]] ||
    fail "unknown procedural scene did not fail closed: $command_output"

run_failure "$cli" inspect-dll --dll /tmp/mako-cli-missing-lossless.dll
[[ $command_output == *'MAKO model DLL inspection failed: failed to stat dll file'* ]] ||
    fail "missing DLL inspection did not fail cleanly: $command_output"

for method in ls1 ls1-performance; do
    for sharpness in 0 0.25 0.5 0.75 1; do
        run_failure "$cli" inspect-dll --dll /tmp/mako-cli-missing-lossless.dll \
            --ls1 "$method" --sharpness "$sharpness"
        # A DLL outside any Steam library has an unknown branch, so a failure
        # still suggests the lsfg-vk branch.
        [[ $command_output == *'{"schema_version":1,"compatible":false,"tested":null,"branch_advice":"lsfg-vk"}'* ]] ||
            fail "selected LS1 inspection did not emit its status contract: $command_output"
    done
done
run_failure "$cli" inspect-dll --dll /tmp/mako-cli-missing-lossless.dll --ls1 unrelated
[[ $command_output == 'error: --ls1 requires ls1 or ls1-performance' ]] ||
    fail "unknown LS1 method was not rejected: $command_output"
run_failure "$cli" inspect-dll --dll /tmp/mako-cli-missing-lossless.dll --ls1 ls1 --sharpness nan
[[ $command_output == *'requires a valid finite number'* ]] ||
    fail "non-finite LS1 sharpness was not rejected: $command_output"

run_failure "$cli" spatial-quality-regression --method unknown-method
[[ $command_output == 'error: unknown spatial quality method: unknown-method' ]] ||
    fail "unknown spatial method did not fail closed: $command_output"

run_failure "$cli" spatial-quality-regression --method native --factor 1.0
[[ $command_output == 'error: spatial quality factor must be above 1.0 and at most 2.0' ]] ||
    fail "Native scaling method parsing regressed: $command_output"

run_failure "$cli" spatial-profile --method unknown-method
[[ $command_output == 'error: unknown spatial profile method: unknown-method' ]] ||
    fail "unknown spatial profile method did not fail closed: $command_output"

run_failure "$cli" spatial-profile --method native --width +1280 --factor +1.0
[[ $command_output == 'error: spatial profile factor must be above 1.0 and at most 2.0' ]] ||
    fail "Native scaling or leading-plus parsing regressed: $command_output"

run_failure "$cli" spatial-profile --method mako --width nope
[[ $command_output == 'error: --width requires a valid finite number: nope' ]] ||
    fail "invalid spatial profile width did not fail cleanly: $command_output"

run_failure "$cli" spatial-profile --method mako --factor nan
[[ $command_output == 'error: --factor requires a valid finite number: nan' ]] ||
    fail "non-finite spatial profile factor did not fail cleanly: $command_output"

run_failure "$cli" spatial-profile --method mako --warmup-ms 60001
[[ $command_output == 'error: spatial profile warm-up time must be at most 60000 ms' ]] ||
    fail "unbounded spatial profile warm-up time was accepted: $command_output"

run_failure "$cli" spatial-profile --method mako --warmup-ms nope
[[ $command_output == 'error: --warmup-ms requires a valid finite number: nope' ]] ||
    fail "invalid spatial profile warm-up time did not fail cleanly: $command_output"

run_failure "$cli" combined-quality-regression --method unknown-method
[[ $command_output == 'error: unknown combined quality spatial method: unknown-method' ]] ||
    fail "unknown combined spatial method did not fail closed: $command_output"

run_failure "$cli" combined-quality-regression --method native --factor 1.0
[[ $command_output == 'error: combined quality factor must be above 1.0 and at most 2.0' ]] ||
    fail "Native combined-scaling method parsing regressed: $command_output"

printf 'mako-cli i18n contract: PASS\n'
