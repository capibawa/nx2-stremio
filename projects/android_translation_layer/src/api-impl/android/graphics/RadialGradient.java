package android.graphics;

public class RadialGradient extends Shader {

	public RadialGradient(float x, float y, float radius, int[] colors, float[] positions, TileMode tile) {
		init(native_create_gradient(RADIAL, new float[] {x, y, radius}, colors, positions, tile.ordinal()));
	}

	public RadialGradient(float x, float y, float radius, long[] colors, float[] positions, TileMode tile) {
		this(x, y, radius, toArgb(colors), positions, tile);
	}

	public RadialGradient(float x, float y, float radius, int color0, int color1, TileMode tile) {
		this(x, y, radius, new int[] {color0, color1}, null, tile);
	}
}
