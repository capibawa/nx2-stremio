package android.animation;

import android.view.animation.AnimationUtils;

/** Tells its listener the time on every frame, until it is ended. */
public class TimeAnimator extends ValueAnimator {

	public static interface TimeListener {
		void onTimeUpdate(TimeAnimator animation, long totalTime, long deltaTime);
	}

	private TimeListener listener;
	private long previousTime = -1;

	public void setTimeListener(TimeListener listener) {
		this.listener = listener;
	}

	@Override
	public void start() {
		previousTime = -1;
		super.start();
	}

	@Override
	boolean animateBasedOnTime(long currentTime) {
		if (listener != null) {
			long deltaTime = previousTime < 0 ? 0 : currentTime - previousTime;
			previousTime = currentTime;
			listener.onTimeUpdate(this, currentTime - mStartTime, deltaTime);
		}
		return false;
	}

	@Override
	public void setCurrentPlayTime(long playTime) {
		long currentTime = AnimationUtils.currentAnimationTimeMillis();
		mStartTime = Math.max(mStartTime, currentTime - playTime);
		mStartTimeCommitted = true;
		animateBasedOnTime(currentTime);
	}

	/* there are no values to animate */
	@Override
	void animateValue(float fraction) {}

	@Override
	void initAnimation() {}
}
