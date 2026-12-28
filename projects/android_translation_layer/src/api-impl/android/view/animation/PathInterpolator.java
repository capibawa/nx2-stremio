package android.view.animation;

import android.graphics.Path;

public class PathInterpolator extends BaseInterpolator {

	// of a cubic Bezier curve from 0, 0 to 1, 1
	private float x1, y1, x2, y2;

	/** TODO: a straight line whatever the path */
	public PathInterpolator(Path path) {}

	public PathInterpolator(float controlX, float controlY) {
		this(2 * controlX / 3, 2 * controlY / 3, (2 * controlX + 1) / 3, (2 * controlY + 1) / 3);
	}

	public PathInterpolator(float controlX1, float controlY1, float controlX2, float controlY2) {
		x1 = controlX1;
		y1 = controlY1;
		x2 = controlX2;
		y2 = controlY2;
	}

	@Override
	public float getInterpolation(float input) {
		if (input <= 0 || input >= 1)
			return input <= 0 ? 0 : 1;
		float low = 0, high = 1;
		while (high - low > 0.0005f) {
			float middle = (low + high) / 2;
			if (bezier(x1, x2, middle) < input)
				low = middle;
			else
				high = middle;
		}
		return bezier(y1, y2, (low + high) / 2);
	}

	private static float bezier(float control1, float control2, float t) {
		return 3 * (1 - t) * (1 - t) * t * control1 + 3 * (1 - t) * t * t * control2 + t * t * t;
	}
}
