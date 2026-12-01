# Camera

On ESPP4-A with Peripherals 0.9, the default video profile records landscape or
portrait 720p H.264 with optional Opus audio. MJPEG profiles remain selectable.
The album uses Host-decoded native video surfaces when supported and can still
open existing MJPEG recordings and photos.

With Peripherals 0.11, ESPP4-A photo profiles can keep the viewfinder active while a JPEG is saved. Pressing the shutter during a save queues the next shot. The gallery shortcut uses the last saved photo in the burst. During H.264 recording the camera writes up to 32 KiB between capture events and drains the remaining bytes before publishing the movie.

Camera saves photos and videos in its private `album/` directory. Existing files remain available after a normal app update.

Open a photo or video, choose **删除 (Delete)**, check the complete filename, then choose **删除 (Delete)** or **取消 (Cancel)**. Only the selected file is removed. The gallery returns to its first page and refreshes its count after deletion. Cancel preserves the file.

On Peripherals 0.8 or later, the gallery can open JPEG photos up to 1 MiB encoded.
Older Hosts keep their existing limit. An H.264 item shows its duration in the
gallery and its first frame in the viewer.

Pause video playback and wait for loading to finish before deleting. Deletion is unavailable while capturing, recording, playing, or loading. The app releases the selected image and playback file before removing it.

Use the supported PXA SDK to build a signed package. Camera requires the workspace peripherals extension; available capture profiles depend on the device.
