package android.graphics;

public class Shader {

	public enum TileMode {
		CLAMP,
		MIRROR,
		REPEAT,
		DECAL
	}

	long native_instance; // 0 for shaders that aren't implemented: the paint's color is used instead
	private Matrix localMatrix;

	protected void init(long ni) {
		native_instance = ni;
	}

	public void setLocalMatrix(Matrix matrix) {
		localMatrix = matrix == null ? null : new Matrix(matrix);
		if (native_instance != 0)
			native_set_local_matrix(native_instance, localMatrix == null ? 0 : localMatrix.native_instance);
	}

	public boolean getLocalMatrix(Matrix matrix) {
		if (localMatrix == null || localMatrix.isIdentity())
			return false;
		matrix.set(localMatrix);
		return true;
	}

	protected void copyLocalMatrix(Shader dest) {
		dest.setLocalMatrix(localMatrix);
	}

	static int[] toArgb(long[] colors) {
		int[] argb = new int[colors.length];
		for (int i = 0; i < colors.length; i++) {
			if ((colors[i] & 0x3fL) != 0)
				throw new UnsupportedOperationException("only sRGB color longs are supported in gradients");
			argb[i] = (int)(colors[i] >>> 32);
		}
		return argb;
	}

	@Override
	protected void finalize() throws Throwable {
		try {
			if (native_instance != 0)
				native_unref(native_instance);
		} finally {
			super.finalize();
		}
	}

	/* the geometry is x0, y0, x1, y1 for linear, cx, cy, radius for radial and cx, cy for sweep gradients */
	static native long native_create_gradient(int type, float[] geometry, int[] colors, float[] positions, int tile_mode);
	static native long native_create_bitmap(long texture, int tile_mode_x, int tile_mode_y);
	private static native void native_set_local_matrix(long shader, long matrix);
	private static native void native_unref(long shader);

	static final int LINEAR = 0;
	static final int RADIAL = 1;
	static final int SWEEP = 2;
}
