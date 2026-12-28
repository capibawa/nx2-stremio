package android.widget;

public interface Checkable {

	public void setChecked(boolean checked);

	public boolean isChecked();

	/** changes the checked state to the other one */
	public void toggle();
}
