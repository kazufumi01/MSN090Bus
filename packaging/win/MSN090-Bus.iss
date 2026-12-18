; MSN090 Bus — Windows インストーラー（Inno Setup 6）
; GitHub Actions から:  iscc /DMyAppVersion=<ver> packaging\win\MSN090-Bus.iss
; AppId は製品ごとに固定。更新で変えない
#define MyAppName "MSN090 Bus"
#define BaseName "MSN090-Bus"
#define Target "MSN090Bus"
#define AppGuid "{{B9360A12-6F13-4E7F-AE39-AB03B95C2FC1}"
#define SupportURL "https://github.com/kazufumi01/MSN090Bus/issues"
#include "common.iss"
