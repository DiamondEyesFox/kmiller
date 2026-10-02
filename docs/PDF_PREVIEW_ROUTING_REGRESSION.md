# Right-hand PDF preview routing regression

2026-09-04. User reported transparent-looking PDF in right preview pane; initial white-paper compositing patch did not change presentation.

Root-cause evidence: Pane::updatePreviewForUrl checks isImageFile before its PDF branch. isImageFile accepted every nonempty QImageReader::imageFormat, including installed PDF image-plugin support. The generic QPixmap image path bypassed Poppler paper compositing. Added synthetic unpainted-page PDF selected through actual Miller/Pane selection. Before routing correction, opaque-white-paper assertion FAILED while fit-to-label passed (log /mnt/steamssd/tmp/kmiller-pane-pdf-before.log).

Correction: exclude PDF suffix/format from generic image classification; route to PDF branch; preserve fit-to-pane aspect-ratio scaling there. Shared white-paper compositing remains PDF-only.

After: build and 11/11 CTests pass. Full contained headless QA passes, including actual preview-pane opaque paper and fit assertions, Quick Look, and ten exits. Evidence root /mnt/steamssd/tmp/kmiller-qa.r6JoZk. No private tax document accessed for tests.

Fresh native copied-settings trial PID 2173434 mapped on workspace 2. Immediate journal observation from 2026-09-04T22:54:08-05:00 had no matching kded6/Windows-drive/UDisks mount-auth events. This is a bounded launch observation, not complete desktop-independence certification. Native PDF acceptance still pending. No installation/commit or live configuration changes.
