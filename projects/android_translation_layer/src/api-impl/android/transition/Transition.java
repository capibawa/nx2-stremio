package android.transition;

import android.graphics.Rect;
import android.animation.TimeInterpolator;
import android.view.View;
import java.util.ArrayList;

public class Transition {

	public interface TransitionListener {
		void onTransitionStart(Transition transition);
		void onTransitionEnd(Transition transition);
		void onTransitionCancel(Transition transition);
		void onTransitionPause(Transition transition);
		void onTransitionResume(Transition transition);
	}

	public static abstract class EpicenterCallback {
		public abstract Rect onGetEpicenter(Transition transition);
	}

	private final ArrayList<TransitionListener> listeners = new ArrayList<>();

	void runAfterLayout(View root) {
		root.post(new Runnable() {
			@Override
			public void run() {
				for (TransitionListener listener : new ArrayList<>(listeners))
					listener.onTransitionStart(Transition.this);
				for (TransitionListener listener : new ArrayList<>(listeners))
					listener.onTransitionEnd(Transition.this);
			}
		});
	}

	public Transition clone() {
		Transition copy = new Transition();
		copy.listeners.addAll(listeners);
		return copy;
	}

	public Transition addListener(TransitionListener listener) {
		listeners.add(listener);
		return this;
	}

	public Transition removeListener(TransitionListener listener) {
		listeners.remove(listener);
		return this;
	}

	public Transition excludeTarget(int targetId, boolean exclude) {
		return this;
	}

	public Transition addTarget(View target) {
		return this;
	}

	public Transition addTarget(String targetName) {
		return this;
	}

	public Transition setDuration(long duration) {
		return this;
	}

	public Transition setInterpolator(TimeInterpolator interpolator) {
		return this;
	}
}
