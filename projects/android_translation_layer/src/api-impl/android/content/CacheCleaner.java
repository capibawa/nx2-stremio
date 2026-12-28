package android.content;

import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import android.util.Log;
import java.io.File;
import java.util.ArrayList;
import java.util.Collections;

/**
 * Deletes the oldest files of an app's cache when it gets large, as Android does when storage runs low.
 * Apps rely on it: Stremio's image cache may take 250 MB, and its web cache has no limit. Here the cache is on the disk that has
 * the app's data, and that has about 150 MB to spare. Folders count too: the web cache makes some for each answer of a server, which
 * take more than the answer.
 */
final class CacheCleaner extends Thread {
	private static final String TAG = "CacheCleaner";
	private static final long LIMIT = 96 << 20;
	private static final long KEPT = 72 << 20;
	private static final long INTERVAL_MS = 10000;

	private final File dir;

	CacheCleaner(File dir) {
		super(TAG);
		this.dir = dir;
		setDaemon(true);
	}

	@Override
	public void run() {
		try {
			while (true) {
				Thread.sleep(INTERVAL_MS);
				clean();
			}
		} catch (InterruptedException e) {
			Log.w(TAG, "stopped, the cache can grow without end now", e);
		}
	}

	private void clean() {
		ArrayList<CachedFile> files = new ArrayList<>();
		collect(dir, files);
		long size = 0;
		for (CachedFile file : files)
			size += file.size;
		if (size <= LIMIT)
			return;
		Collections.sort(files);
		long before = size;
		int deleted = 0;
		for (CachedFile file : files) {
			if (size <= KEPT)
				break;
			if (file.path.delete()) {   // a folder only once it is empty
				size -= file.size;
				deleted++;
			}
		}
		Log.i(TAG, "the cache had " + (before >> 20) + " MB in " + files.size() + " files, " + (size >> 20) + " MB without the oldest " + deleted);
	}

	private static void collect(File dir, ArrayList<CachedFile> files) {
		String[] names = dir.list();
		if (names == null)
			return;
		for (String name : names) {
			File path = new File(dir, name);
			try {
				StructStat stat = Os.lstat(path.getPath());
				if (OsConstants.S_ISDIR(stat.st_mode))
					collect(path, files);
				if (stat.st_blocks > 0)
					files.add(new CachedFile(path, stat.st_blocks * 512, stat.st_mtime));
			} catch (ErrnoException e) {
				// the app has deleted it in the meantime
			}
		}
	}

	private static final class CachedFile implements Comparable<CachedFile> {
		final File path;
		final long size;
		final long written;

		CachedFile(File path, long size, long written) {
			this.path = path;
			this.size = size;
			this.written = written;
		}

		@Override
		public int compareTo(CachedFile other) {
			return Long.compare(written, other.written);
		}
	}
}
