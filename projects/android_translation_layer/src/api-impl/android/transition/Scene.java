package android.transition;

import android.view.ViewGroup;

public final class Scene {
	private final ViewGroup root;
	private Runnable enter_action;
	private Runnable exit_action;

	public Scene(ViewGroup sceneRoot) {
		root = sceneRoot;
	}

	public ViewGroup getSceneRoot() {
		return root;
	}

	public void setEnterAction(Runnable action) {
		enter_action = action;
	}

	public void setExitAction(Runnable action) {
		exit_action = action;
	}

	public void enter() {
		if (enter_action != null)
			enter_action.run();
	}

	public void exit() {
		if (exit_action != null)
			exit_action.run();
	}
}
