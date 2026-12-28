package android.util;

import java.util.Objects;

/** Immutable, both ends included. */
public final class Range<T extends Comparable<? super T>> {
	private final T mLower;
	private final T mUpper;

	public Range(T lower, T upper) {
		mLower = Objects.requireNonNull(lower, "lower must not be null");
		mUpper = Objects.requireNonNull(upper, "upper must not be null");
		if (lower.compareTo(upper) > 0)
			throw new IllegalArgumentException("lower must be less than or equal to upper");
	}

	public static <T extends Comparable<? super T>> Range<T> create(T lower, T upper) {
		return new Range<T>(lower, upper);
	}

	public T getLower() {
		return mLower;
	}

	public T getUpper() {
		return mUpper;
	}

	public boolean contains(T value) {
		return value.compareTo(mLower) >= 0 && value.compareTo(mUpper) <= 0;
	}

	public boolean contains(Range<T> range) {
		return range.mLower.compareTo(mLower) >= 0 && range.mUpper.compareTo(mUpper) <= 0;
	}

	public T clamp(T value) {
		return value.compareTo(mLower) < 0 ? mLower : value.compareTo(mUpper) > 0 ? mUpper : value;
	}

	public Range<T> intersect(Range<T> range) {
		return intersect(range.mLower, range.mUpper);
	}

	public Range<T> intersect(T lower, T upper) {
		return create(lower.compareTo(mLower) > 0 ? lower : mLower, upper.compareTo(mUpper) < 0 ? upper : mUpper);
	}

	public Range<T> extend(Range<T> range) {
		return extend(range.mLower, range.mUpper);
	}

	public Range<T> extend(T lower, T upper) {
		return create(lower.compareTo(mLower) < 0 ? lower : mLower, upper.compareTo(mUpper) > 0 ? upper : mUpper);
	}

	public Range<T> extend(T value) {
		return extend(value, value);
	}

	@Override
	public boolean equals(Object other) {
		return other instanceof Range && mLower.equals(((Range<?>)other).mLower) && mUpper.equals(((Range<?>)other).mUpper);
	}

	@Override
	public int hashCode() {
		return Objects.hash(mLower, mUpper);
	}

	@Override
	public String toString() {
		return "[" + mLower + ", " + mUpper + "]";
	}
}
