package android.view;

import java.util.ArrayDeque;

/** How fast the finger moves: over the last tenth of a second, as what came before says nothing about a throw. */
public class VelocityTracker {
	private static final long HORIZON_MS = 100;

	private static class Sample {
		float x;
		float y;
		long time;
	}

	private final ArrayDeque<Sample> samples = new ArrayDeque<Sample>();
	private float xVelocity;
	private float yVelocity;

	public static VelocityTracker obtain() {
		return new VelocityTracker();
	}

	public void addMovement(MotionEvent event) {
		if (event.getActionMasked() == MotionEvent.ACTION_DOWN)
			clear();
		Sample sample = new Sample();
		sample.x = event.getX();
		sample.y = event.getY();
		sample.time = event.getEventTime();
		samples.addLast(sample);
		while (sample.time - samples.getFirst().time > HORIZON_MS)
			samples.removeFirst();
	}

	public void recycle() {
		clear();
	}

	public void computeCurrentVelocity(int units) {
		computeCurrentVelocity(units, Float.MAX_VALUE);
	}

	/* units: 1000 for pixels a second */
	public void computeCurrentVelocity(int units, float maxVelocity) {
		xVelocity = yVelocity = 0;
		if (samples.isEmpty())
			return;
		Sample first = samples.getFirst();
		Sample last = samples.getLast();
		if (last.time == first.time)
			return;
		float scale = (float)units / (last.time - first.time);
		xVelocity = Math.max(-maxVelocity, Math.min((last.x - first.x) * scale, maxVelocity));
		yVelocity = Math.max(-maxVelocity, Math.min((last.y - first.y) * scale, maxVelocity));
	}

	public float getXVelocity() {
		return xVelocity;
	}

	public float getXVelocity(int id) {
		return xVelocity;
	}

	public float getYVelocity() {
		return yVelocity;
	}

	public float getYVelocity(int id) {
		return yVelocity;
	}

	public void clear() {
		samples.clear();
	}
}
