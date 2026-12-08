param(
  [string]$Compiler = "g++",
  [string[]]$CompilerArguments = @()
)

$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$Build = Join-Path $Root "tests\host\build"
New-Item -ItemType Directory -Force -Path $Build | Out-Null
$Output = Join-Path $Build "doorbell_logic_tests.exe"

& $Compiler @CompilerArguments -std=gnu++17 -Wall -Wextra -Werror `
  -I"$Root\tests\host" `
  -I"$Root\SmartDoorbell" `
  "$Root\tests\host\DoorbellLogicTests.cpp" `
  "$Root\SmartDoorbell\SessionManager.cpp" `
  "$Root\SmartDoorbell\DeliveryManager.cpp" `
  "$Root\SmartDoorbell\ConnectivityManager.cpp" `
  "$Root\SmartDoorbell\OfflineSummaryManager.cpp" `
  "$Root\SmartDoorbell\BellDetector.cpp" `
  -o $Output
if ($LASTEXITCODE -ne 0) {
  throw "Host test compilation failed (exit $LASTEXITCODE)."
}

& $Output
if ($LASTEXITCODE -ne 0) {
  throw "Host logic tests failed (exit $LASTEXITCODE)."
}

$MessagesOutput = Join-Path $Build "message_formatter_tests.exe"
& $Compiler @CompilerArguments -std=gnu++17 -Wall -Wextra -Werror `
  -I"$Root\tests\host" `
  -I"$Root\SmartDoorbell" `
  "$Root\tests\host\MessageFormatterTests.cpp" `
  "$Root\SmartDoorbell\MessageFormatter.cpp" `
  "$Root\SmartDoorbell\OfflineSummaryManager.cpp" `
  -o $MessagesOutput
if ($LASTEXITCODE -ne 0) {
  throw "Message test compilation failed (exit $LASTEXITCODE)."
}
& $MessagesOutput
if ($LASTEXITCODE -ne 0) {
  throw "Message tests failed (exit $LASTEXITCODE)."
}

$OtaOutput = Join-Path $Build "function_protocol_tests.exe"
& $Compiler @CompilerArguments -std=gnu++17 -Wall -Wextra -Werror `
  -I"$Root\SmartDoorbell" `
  "$Root\tests\host\FunctionProtocolTests.cpp" `
  -o $OtaOutput
if ($LASTEXITCODE -ne 0) {
  throw "OTA protocol test compilation failed (exit $LASTEXITCODE)."
}
& $OtaOutput
if ($LASTEXITCODE -ne 0) {
  throw "OTA protocol tests failed (exit $LASTEXITCODE)."
}

$VisitOutput = Join-Path $Build "visit_log_tests.exe"
& $Compiler @CompilerArguments -std=gnu++17 -Wall -Wextra -Werror `
  -I"$Root\SmartDoorbell" `
  "$Root\tests\host\VisitLogTests.cpp" `
  -o $VisitOutput
if ($LASTEXITCODE -ne 0) {
  throw "Visit log test compilation failed (exit $LASTEXITCODE)."
}
& $VisitOutput
if ($LASTEXITCODE -ne 0) {
  throw "Visit log tests failed (exit $LASTEXITCODE)."
}
