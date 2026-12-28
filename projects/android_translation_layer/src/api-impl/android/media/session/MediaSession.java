package android.media.session;

import android.annotation.NonNull;
import android.annotation.Nullable;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.media.AudioAttributes;
import android.media.MediaDescription;
import android.media.MediaMetadata;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.ResultReceiver;
import android.view.KeyEvent;
import java.util.List;

public class MediaSession {

	/** the one whose player gets the media keys */
	private static MediaSession active;

	private Callback callback;
	private PlaybackState state;

	public static final class Token {}

	public static class QueueItem {
		long id;
		MediaDescription description;

		public QueueItem(MediaDescription description, long id) {
			this.description = description;
			this.id = id;
		}
	}

	public MediaSession(Context context, String tag) {}

	public Token getSessionToken() {
		return new Token();
	}

	public void setFlags(int flags) {}

	public void setCallback(Callback callback, Handler handler) {
		setCallback(callback);
	}

	public void setCallback(Callback callback) {
		this.callback = callback;
	}

	public void setMediaButtonReceiver(PendingIntent pendingIntent) {}

	public void setActive(boolean active) {
		if (active)
			MediaSession.active = this;
		else if (isActive())
			MediaSession.active = null;
	}

	/** hidden in Android, but androidx asks for it at every media key */
	public String getCallingPackage() {
		return null;
	}

	public void setPlaybackState(PlaybackState state) {
		this.state = state;
	}

	public void setMetadata(MediaMetadata metadata) {}

	public void setQueue(List<QueueItem> queue) {}

	public void release() {
		if (isActive())
			setCallback(null); // it holds the player and the film's picture
		setActive(false);
	}

	public void setPlaybackToLocal(AudioAttributes audioAttributes) {}

	public void setExtras(Bundle extras) {}

	public void setSessionActivity(PendingIntent pendingIntent) {}

	public boolean isActive() {
		return active == this;
	}

	/** What Android does with a media key that no view has taken. */
	public static boolean dispatchMediaKey(KeyEvent event) {
		if (event.getKeyCode() != KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE || active == null || active.callback == null || active.state == null)
			return false;
		if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
			boolean playing = active.state.state == PlaybackState.STATE_PLAYING;
			long wanted = PlaybackState.ACTION_PLAY_PAUSE | (playing ? PlaybackState.ACTION_PAUSE : PlaybackState.ACTION_PLAY);
			if ((active.state.actions & wanted) != 0) {
				if (playing)
					active.callback.onPause();
				else
					active.callback.onPlay();
			}
		}
		return true;
	}

	public void setRatingType(int ratingType) {}

	public void setQueueTitle(CharSequence title) {}

	public abstract static class Callback {
		public Callback() {}

		public void onCommand(@NonNull String command, @Nullable Bundle args, @Nullable ResultReceiver cb) {}

		public boolean onMediaButtonEvent(@NonNull Intent mediaButtonIntent) { return false; }

		public void onPrepare() {}

		public void onPrepareFromMediaId(String mediaId, Bundle extras) {}

		public void onPrepareFromSearch(String query, Bundle extras) {}

		public void onPrepareFromUri(Uri uri, Bundle extras) {}

		public void onPlay() {}

		public void onPlayFromSearch(String query, Bundle extras) {}

		public void onPlayFromMediaId(String mediaId, Bundle extras) {}

		public void onPlayFromUri(Uri uri, Bundle extras) {}

		public void onSkipToQueueItem(long id) {}

		public void onPause() {}

		public void onSkipToNext() {}

		public void onSkipToPrevious() {}

		public void onFastForward() {}

		public void onRewind() {}

		public void onStop() {}

		public void onSeekTo(long pos) {}

		//public void onSetRating(@NonNull Rating rating) {}

		public void onSetPlaybackSpeed(float speed) {}

		public void onCustomAction(@NonNull String action, @Nullable Bundle extras) {}
	}
}
