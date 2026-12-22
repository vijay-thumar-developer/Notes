# Make It Permanent: Classic Full Context Menu (Windows 11)

Restore the **classic, full context menu** in Windows 11 so it appears
by default when you right-click files, folders, or the desktop.

## Enable the classic context menu

1.  Open **Command Prompt** or **Windows Terminal**. Administrator
    access is usually not required because this change applies to the
    current user.
2.  Copy and run this command:

``` cmd
reg add "HKCU\Software\Classes\CLSID\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}\InProcServer32" /f /ve
```

3.  Restart Windows Explorer so the change takes effect:
    -   Press **Ctrl + Shift + Esc** to open Task Manager.
    -   Find **Windows Explorer** in the process list.
    -   Right-click it and select **Restart**.

    Alternatively, restart your PC.

## Restore the default Windows 11 context menu

To undo the change, copy and run:

``` cmd
reg delete "HKCU\Software\Classes\CLSID\{86ca1aa0-34aa-4e8b-a509-50c905bae2a2}" /f
```

Restart Windows Explorer or reboot your PC again.

## Notes

-   These commands modify the registry for the **current Windows user**
    (`HKCU`).
-   The change may not appear until Windows Explorer restarts.
-   Registry edits carry risk. Run only commands you understand, and
    consider creating a restore point before making system changes.

## References

-   [XDA Developers -- Classic Windows 11 context menu
    guide](https://www.xda-developers.com/)
-   [Microsoft Q&A -- Windows 11 context menu
    discussions](https://learn.microsoft.com/en-us/answers/)
