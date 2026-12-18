# Antigravity IDE: install from the tar file (Linux)

- **Download page:** https://antigravity.google/download/linux (choose **Antigravity IDE**, not the separate "Antigravity" app)
- **Installs to:** `/opt/antigravity-ide`
- **Last worked:** 18 December 2026

Already installed? Go to [Update to a new version](#update-to-a-new-version).

## First-time install

### 1. Check your processor type

```bash
uname -m
```

`x86_64` means x64, and `aarch64` means ARM64.

### 2. Download the file

Download the matching `Antigravity IDE.tar.gz` into `~/Downloads`.

### 3. Extract it

```bash
cd ~/Downloads
sudo mkdir -p /opt/antigravity-ide
sudo tar -xzf "Antigravity IDE.tar.gz" -C /opt/antigravity-ide --strip-components=1 --no-same-owner
```

Keep the quotes, because the file name has a space.

### 4. Check the files

```bash
ls -l /opt/antigravity-ide/antigravity-ide /opt/antigravity-ide/chrome-sandbox
```

Both files should be listed. If not, stop here: the archive layout may have changed.

### 5. Fix the sandbox permissions

```bash
sudo chown root:root /opt/antigravity-ide/chrome-sandbox
sudo chmod 4755 /opt/antigravity-ide/chrome-sandbox
```

### 6. Add the terminal command

```bash
sudo ln -sf /opt/antigravity-ide/antigravity-ide /usr/local/bin/antigravity-ide
```

### 7. Add it to the apps menu

```bash
mkdir -p ~/.local/share/applications
cat > ~/.local/share/applications/antigravity-ide.desktop << 'EOF'
[Desktop Entry]
Name=Antigravity IDE
Comment=AI Powered IDE
Exec=/opt/antigravity-ide/antigravity-ide %F
Icon=/opt/antigravity-ide/resources/app/resources/linux/code.png
Terminal=false
Type=Application
Categories=Development;IDE;
StartupNotify=true
StartupWMClass=antigravity-ide
EOF
update-desktop-database ~/.local/share/applications
```

If the last command isn't found, log out and back in instead.

### 8. Launch it

Open it from the apps menu, or run this without `sudo`:

```bash
antigravity-ide
```

Follow the setup screens and sign in with your Google account.

## Update to a new version

The terminal command and menu entry stay in place, so you only replace the app files.

1. Close the IDE.
2. Delete the old `Antigravity IDE.tar.gz` from `~/Downloads`, so the new one doesn't get a different name such as `Antigravity IDE (1).tar.gz`.
3. Download the new file into `~/Downloads`.
4. Check that the download is complete:

   ```bash
   cd ~/Downloads
   tar -tzf "Antigravity IDE.tar.gz" > /dev/null && echo "File is OK"
   ```

   Continue only if you see `File is OK`.

5. Replace the old version:

   ```bash
   sudo rm -rf /opt/antigravity-ide
   sudo mkdir -p /opt/antigravity-ide
   sudo tar -xzf "Antigravity IDE.tar.gz" -C /opt/antigravity-ide --strip-components=1 --no-same-owner
   ```

6. Check the files:

   ```bash
   ls -l /opt/antigravity-ide/antigravity-ide /opt/antigravity-ide/chrome-sandbox
   ```

7. Fix the sandbox permissions:

   ```bash
   sudo chown root:root /opt/antigravity-ide/chrome-sandbox
   sudo chmod 4755 /opt/antigravity-ide/chrome-sandbox
   ```

8. Open the IDE.

## Uninstall

```bash
sudo rm -rf /opt/antigravity-ide
sudo rm -f /usr/local/bin/antigravity-ide
rm -f ~/.local/share/applications/antigravity-ide.desktop
```

## Common problems

| Problem | Fix |
|---|---|
| Error mentions `chrome-sandbox` | Run install step 5 again |
| `antigravity-ide: command not found` | Run install step 6 again |
| Missing from the apps menu | Run install step 7 again, then log out and back in |
| `tar: Cannot open: No such file` | Run `ls ~/Downloads` and use the exact file name shown |
