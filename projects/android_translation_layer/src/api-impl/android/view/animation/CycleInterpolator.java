package android.view.animation;

public class CycleInterpolator extends BaseInterpolator {

	private float cycles = 1;


	public CycleInterpolator(float cycles) {
		this.cycles = cycles;
	}

	@Override
	public float getInterpolation(float input) {
		return (float)Math.sin(2 * cycles * Math.PI * input);
	}
}
