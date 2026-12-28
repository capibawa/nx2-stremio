package android.transition;

import android.view.ViewGroup;

/** Transitions are not animated: the change is there at once, and those waiting for the end are told. */
public class TransitionManager {
	public static void go(Scene scene) {
		go(scene, null);
	}

	public static void go(Scene scene, Transition transition) {
		if (transition != null)
			transition.runAfterLayout(scene.getSceneRoot());
		scene.enter();
	}

	public static void beginDelayedTransition(ViewGroup sceneRoot) {}

	public static void beginDelayedTransition(ViewGroup sceneRoot, Transition transition) {
		if (transition != null)
			transition.runAfterLayout(sceneRoot);
	}

	public static void endTransitions(ViewGroup sceneRoot) {}
}
