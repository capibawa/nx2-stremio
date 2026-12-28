package android.view;

import android.graphics.Rect;
import java.util.ArrayList;

/** Finds the next view to focus in a direction, by Android's rules. */
public class FocusFinder {

	private static final FocusFinder instance = new FocusFinder();

	public static FocusFinder getInstance() {
		return instance;
	}

	public final View findNextFocus(ViewGroup root, View focused, int direction) {
		if (focused != null) {
			View next = findUserSetNextFocus(root, focused, direction);
			if (next != null)
				return next;
		}
		ArrayList<View> focusables = new ArrayList<View>();
		root.addFocusables(focusables, direction);
		if (focusables.isEmpty())
			return null;
		if (direction == View.FOCUS_FORWARD || direction == View.FOCUS_BACKWARD) {
			int count = focusables.size();
			int i = focused == null ? -1 : focusables.indexOf(focused);
			if (direction == View.FOCUS_FORWARD)
				return focusables.get((i + 1) % count);
			return focusables.get(i > 0 ? i - 1 : count - 1);
		}
		Rect rect = new Rect();
		if (focused != null) {
			focused.getFocusedRect(rect);
			root.offsetDescendantRectToMyCoords(focused, rect);
		} else if (direction == View.FOCUS_RIGHT || direction == View.FOCUS_DOWN) {
			int x = root.getScrollX();
			int y = root.getScrollY();
			rect.set(x, y, x, y);
		} else {
			int x = root.getScrollX() + root.getWidth();
			int y = root.getScrollY() + root.getHeight();
			rect.set(x, y, x, y);
		}
		return findNearest(focusables, root, focused, rect, direction);
	}

	public View findNextFocusFromRect(ViewGroup root, Rect focusedRect, int direction) {
		ArrayList<View> focusables = new ArrayList<View>();
		root.addFocusables(focusables, direction);
		return findNearest(focusables, root, null, focusedRect, direction);
	}

	private static View findUserSetNextFocus(View root, View focused, int direction) {
		View next = focused.findUserSetNextFocus(root, direction);
		View cycleCheck = next;
		boolean cycleStep = true;
		while (next != null) {
			if (next.isFocusable() && next.getVisibility() == View.VISIBLE)
				return next;
			next = next.findUserSetNextFocus(root, direction);
			cycleStep = !cycleStep;
			if (cycleStep) {
				cycleCheck = cycleCheck.findUserSetNextFocus(root, direction);
				if (cycleCheck == next)
					break;
			}
		}
		return null;
	}

	private static View findNearest(ArrayList<View> focusables, ViewGroup root, View focused, Rect source, int direction) {
		// start with a candidate that is worse than any other: beyond the opposite edge
		Rect best = new Rect(source);
		switch (direction) {
			case View.FOCUS_LEFT:
				best.offset(source.width() + 1, 0);
				break;
			case View.FOCUS_RIGHT:
				best.offset(-(source.width() + 1), 0);
				break;
			case View.FOCUS_UP:
				best.offset(0, source.height() + 1);
				break;
			case View.FOCUS_DOWN:
				best.offset(0, -(source.height() + 1));
				break;
			default:
				throw new IllegalArgumentException("Unknown direction: " + direction);
		}
		View closest = null;
		Rect rect = new Rect();
		for (View view : focusables) {
			if (view == focused || view == root)
				continue;
			view.getFocusedRect(rect);
			root.offsetDescendantRectToMyCoords(view, rect);
			if (isBetterCandidate(direction, source, rect, best)) {
				best.set(rect);
				closest = view;
			}
		}
		return closest;
	}

	private static boolean isBetterCandidate(int direction, Rect source, Rect rect1, Rect rect2) {
		if (!isCandidate(source, rect1, direction))
			return false;
		if (!isCandidate(source, rect2, direction))
			return true;
		if (beamBeats(direction, source, rect1, rect2))
			return true;
		if (beamBeats(direction, source, rect2, rect1))
			return false;
		return weightedDistance(direction, source, rect1) < weightedDistance(direction, source, rect2);
	}

	/* rect1 is in the direction's beam and rect2 isn't, and is further away than rect1 */
	private static boolean beamBeats(int direction, Rect source, Rect rect1, Rect rect2) {
		if (beamsOverlap(direction, source, rect2) || !beamsOverlap(direction, source, rect1))
			return false;
		if (!isToDirectionOf(direction, source, rect2))
			return true;
		if (direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT)
			return true;
		return majorAxisDistance(direction, source, rect1) < majorAxisDistanceToFarEdge(direction, source, rect2);
	}

	private static long weightedDistance(int direction, Rect source, Rect rect) {
		long major = majorAxisDistance(direction, source, rect);
		long minor = minorAxisDistance(direction, source, rect);
		return 13 * major * major + minor * minor;
	}

	private static boolean isCandidate(Rect src, Rect dest, int direction) {
		switch (direction) {
			case View.FOCUS_LEFT:
				return (src.right > dest.right || src.left >= dest.right) && src.left > dest.left;
			case View.FOCUS_RIGHT:
				return (src.left < dest.left || src.right <= dest.left) && src.right < dest.right;
			case View.FOCUS_UP:
				return (src.bottom > dest.bottom || src.top >= dest.bottom) && src.top > dest.top;
			default:
				return (src.top < dest.top || src.bottom <= dest.top) && src.bottom < dest.bottom;
		}
	}

	private static boolean beamsOverlap(int direction, Rect rect1, Rect rect2) {
		if (direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT)
			return rect2.bottom > rect1.top && rect2.top < rect1.bottom;
		return rect2.right > rect1.left && rect2.left < rect1.right;
	}

	private static boolean isToDirectionOf(int direction, Rect src, Rect dest) {
		switch (direction) {
			case View.FOCUS_LEFT:
				return src.left >= dest.right;
			case View.FOCUS_RIGHT:
				return src.right <= dest.left;
			case View.FOCUS_UP:
				return src.top >= dest.bottom;
			default:
				return src.bottom <= dest.top;
		}
	}

	private static int majorAxisDistance(int direction, Rect source, Rect dest) {
		switch (direction) {
			case View.FOCUS_LEFT:
				return Math.max(0, source.left - dest.right);
			case View.FOCUS_RIGHT:
				return Math.max(0, dest.left - source.right);
			case View.FOCUS_UP:
				return Math.max(0, source.top - dest.bottom);
			default:
				return Math.max(0, dest.top - source.bottom);
		}
	}

	private static int majorAxisDistanceToFarEdge(int direction, Rect source, Rect dest) {
		switch (direction) {
			case View.FOCUS_LEFT:
				return Math.max(1, source.left - dest.left);
			case View.FOCUS_RIGHT:
				return Math.max(1, dest.right - source.right);
			case View.FOCUS_UP:
				return Math.max(1, source.top - dest.top);
			default:
				return Math.max(1, dest.bottom - source.bottom);
		}
	}

	private static int minorAxisDistance(int direction, Rect source, Rect dest) {
		if (direction == View.FOCUS_LEFT || direction == View.FOCUS_RIGHT)
			return Math.abs(source.centerY() - dest.centerY());
		return Math.abs(source.centerX() - dest.centerX());
	}
}
