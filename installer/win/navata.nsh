; FCP NAVATA - parte personalizzata del setup Windows (electron-builder, NSIS), 11/12/2026.
; - l'app di misura in C:\Program Files\FCP NAVATA: il plugin la cerca li' (tasto MEASURE A SPACE, WebEditorWin.cpp);
; - plugin VST3 nella cartella comune C:\Program Files\Common Files\VST3 (tutte le DAW la controllano);
; - alla fine propone FCP Factory (installer nella cartella di installazione), niente domanda negli aggiornamenti silenziosi.
!macro customInstall
  SetShellVarContext all
  CreateDirectory "$COMMONFILES64\VST3"
  RMDir /r "$COMMONFILES64\VST3\FCP NAVATA.vst3"
  CopyFiles /SILENT "$INSTDIR\resources\FCP NAVATA.vst3" "$COMMONFILES64\VST3"
  IfSilent fcpFactoryDone
  IfFileExists "$INSTDIR\FCP-Factory-win-setup.exe" 0 fcpFactoryDone
  MessageBox MB_YESNO|MB_ICONQUESTION "Install FCP Factory too? It is the free app to download and update all FCP software, manuals, patches and tutorials.$\r$\n$\r$\nInstallare anche FCP Factory? È l'app gratuita per scaricare e aggiornare tutti i software FCP, i manuali, le patch e i tutorial." IDNO fcpFactoryDone
  Exec '"$INSTDIR\FCP-Factory-win-setup.exe"'
  fcpFactoryDone:
!macroend

!macro customUnInstall
  SetShellVarContext all
  RMDir /r "$COMMONFILES64\VST3\FCP NAVATA.vst3"
!macroend
