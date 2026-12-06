Unicode true
Target amd64-unicode
RequestExecutionLevel user
ManifestDPIAware true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "WinVer.nsh"

!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Orbita.Fractals"
!define EXE "$INSTDIR\Orbita.exe"
!define EXT "Software\Classes\.orbita"
!define ID "Orbita.Fractals.Project"
!define PROG "Software\Classes\${ID}"
Name "Орбита 1.0.1"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\Orbita"
SetCompressor /SOLID lzma
CRCCheck force
ShowInstDetails nevershow
ShowUninstDetails nevershow
BrandingText "Орбита   ·   Windows x64"
VIProductVersion "1.0.1.0"
VIAddVersionKey /LANG=1049 "ProductName" "Орбита"
VIAddVersionKey /LANG=1049 "FileDescription" "Установка Орбиты"
VIAddVersionKey /LANG=1049 "ProductVersion" "1.0.1"
VIAddVersionKey /LANG=1049 "FileVersion" "1.0.1"
VIAddVersionKey /LANG=1049 "LegalCopyright" "Проект «Орбита»"

!define MUI_ICON "packaging\Orbita.ico"
!define MUI_UNICON "packaging\Orbita.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "packaging\sidebar.bmp"
!define MUI_WELCOMEPAGE_TITLE "Орбита 1.0.1"
!define MUI_WELCOMEPAGE_TEXT "Исследуйте фракталы, составляйте формулы и сохраняйте изображения в PNG и JPEG.$\r$\n$\r$\nПрограмма установится для вашей учётной записи в папку$\r$\n$INSTDIR$\r$\n$\r$\nПотребуется видеокарта с драйвером Vulkan, поддержкой FP64 и таймера GPU.$\r$\n$\r$\nПеред повторной установкой закройте «Орбиту»."
!insertmacro MUI_PAGE_WELCOME
!define MUI_COMPONENTSPAGE_NODESC
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Запустить «Орбиту»"
!define MUI_FINISHPAGE_TEXT "В меню «Проект» доступны «Галерея примеров» и «Руководство пользователя (PDF)». Открыть руководство можно также сочетанием Ctrl+F1."
!insertmacro MUI_PAGE_FINISH
!define MUI_UNCONFIRMPAGE_TEXT_TOP "Мастер удалит файлы «Орбиты» и её ярлыки. Личные проекты и изображения в ваших папках сохранятся."
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"

!macro CHECK_CLOSED
    IfFileExists "${EXE}" 0 closed
    System::Call 'kernel32::CreateFileW(w "${EXE}", i 0x40000000, i 0, p 0, i 3, i 128, p 0) p.r0'
    ${If} $0 == -1
        MessageBox MB_OK|MB_ICONEXCLAMATION "Программа запущена или файл занят. Сохраните проект, закройте «Орбиту» и повторите попытку." /SD IDOK
        SetErrorLevel 2
        Abort
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r0)'
    closed:
!macroend

Function .onInit
    SetShellVarContext current
    SetRegView 64
    StrCpy $INSTDIR "$LOCALAPPDATA\Programs\Orbita"
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_OK "Для работы нужна Windows 10 или 11 x64." /SD IDOK
        SetErrorLevel 3
        Abort
    ${EndIf}
    IfFileExists "$SYSDIR\vulkan-1.dll" vulkan_ok
    MessageBox MB_OK|MB_ICONSTOP "В системе не найден Vulkan. Установите драйвер видеокарты с поддержкой Vulkan." /SD IDOK
    SetErrorLevel 3
    Abort
    vulkan_ok:
    ReadRegStr $1 HKCU "${KEY}" "InstallLocation"
    ${If} $1 != $INSTDIR
        IfFileExists "$INSTDIR\*.*" conflict
        IfFileExists "$SMPROGRAMS\Орбита.lnk" conflict
        Goto no_conflict
        conflict:
        MessageBox MB_OK|MB_ICONSTOP "Папка или ярлык с таким именем уже существует. Проверьте содержимое перед установкой." /SD IDOK
        SetErrorLevel 3
        Abort
        no_conflict:
    ${EndIf}
    !insertmacro CHECK_CLOSED
FunctionEnd

Section "Приложение и ярлык в меню «Пуск»"
    SectionIn RO
    ClearErrors
    SetOutPath "$INSTDIR"
    ; NSIS preserves these timestamps. Leave identical runtime releases in place.
    SetOverwrite ifdiff
    File /r /x Orbita.exe /x Guide.txt /x Guide.pdf "${STAGE}\app\*"
    SetOutPath "$INSTDIR"
    SetOverwrite on
    File "${STAGE}\app\Guide.txt"
    File "${STAGE}\app\Guide.pdf"
    File "${STAGE}\app\Orbita.exe"
    WriteUninstaller "$INSTDIR\Uninstall.exe"
    IfErrors failed
    WriteRegStr HKCU "${KEY}" "DisplayName" "Орбита"
    WriteRegStr HKCU "${KEY}" "DisplayVersion" "1.0.1"
    WriteRegStr HKCU "${KEY}" "DisplayIcon" '"${EXE}",0'
    WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKCU "${KEY}" "EstimatedSize" ${SIZE}
    WriteRegDWORD HKCU "${KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
    SetOutPath "$DOCUMENTS"
    CreateShortcut "$SMPROGRAMS\Орбита.lnk" "${EXE}"
    IfErrors failed done
    failed:
        MessageBox MB_OK|MB_ICONSTOP "Установка не завершена. Проверьте свободное место и доступ к папке." /SD IDOK
        SetErrorLevel 4
        Abort
    done:
SectionEnd

Section "Открывать проекты .orbita в проводнике"
    WriteRegStr HKCU "${PROG}" "" "Проект Орбиты"
    WriteRegStr HKCU "${PROG}\DefaultIcon" "" '"${EXE}",0'
    WriteRegStr HKCU "${PROG}\shell\open\command" "" '"${EXE}" "%1"'
    WriteRegStr HKCU "${EXT}\OpenWithProgids" "${ID}" ""
    ReadRegStr $0 HKCR ".orbita" ""
    ${If} $0 == ""
        WriteRegStr HKCU "${EXT}" "" "${ID}"
    ${EndIf}
    System::Call 'shell32::SHChangeNotify(i 0x8000000,i 0,p 0,p 0)'
SectionEnd

Section /o "Создать ярлык на рабочем столе"
    IfFileExists "$DESKTOP\Орбита.lnk" done
    ClearErrors
    CreateShortcut "$DESKTOP\Орбита.lnk" "${EXE}"
    IfErrors done
    WriteRegDWORD HKCU "${KEY}" "DesktopLink" 1
    done:
SectionEnd

Function un.onInit
    SetShellVarContext current
    SetRegView 64
    ReadRegStr $1 HKCU "${KEY}" "InstallLocation"
    ${If} $INSTDIR != "$LOCALAPPDATA\Programs\Orbita"
    ${OrIf} $1 != $INSTDIR
        MessageBox MB_OK "Папка приложения не совпадает с записью в Windows." /SD IDOK
        SetErrorLevel 2
        Abort
    ${EndIf}
    !insertmacro CHECK_CLOSED
FunctionEnd

Section "Uninstall"
    SetOutPath "$TEMP"
    !include "${STAGE}\removal.nsh"
    Delete "$SMPROGRAMS\Орбита.lnk"
    ReadRegDWORD $0 HKCU "${KEY}" "DesktopLink"
    ${If} $0 == 1
        Delete "$DESKTOP\Орбита.lnk"
    ${EndIf}
    ReadRegStr $0 HKCU "${PROG}\shell\open\command" ""
    ${If} $0 == '"${EXE}" "%1"'
        ReadRegStr $0 HKCU "${EXT}" ""
        ${If} $0 == "${ID}"
            DeleteRegValue HKCU "${EXT}" ""
        ${EndIf}
        DeleteRegValue HKCU "${EXT}\OpenWithProgids" "${ID}"
        DeleteRegKey /ifempty HKCU "${EXT}\OpenWithProgids"
        DeleteRegKey /ifempty HKCU "${EXT}"
        DeleteRegKey HKCU "${PROG}"
        System::Call 'shell32::SHChangeNotify(i 0x8000000,i 0,p 0,p 0)'
    ${EndIf}
    DeleteRegKey HKCU "${KEY}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd

