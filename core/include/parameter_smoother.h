// parameter_smoother.h
// One-pole IIR filter for smooth parameter transitions

#pragma once

#include <cmath>

namespace Steinberg {
namespace SimplePanner {

/**
 * @brief One-pole IIR filter for smooth parameter transitions
 *
 * Provides smooth parameter changes to avoid clicks and pops in audio processing.
 * Uses a simple one-pole low-pass filter with configurable smoothing time.
 */
class ParameterSmoother {
public:
    /**
     * @brief Constructor
     * @param smoothingTimeMs Smoothing time constant in milliseconds (default: 10ms)
     *
     * The smoothing time is the time it takes to reach ~63% of the target value.
     */
    ParameterSmoother(float smoothingTimeMs = 10.0f)
        : mCurrentValue(0.0)
        , mTargetValue(0.0)
        , mSmoothingTimeMs(smoothingTimeMs)
        , mSampleRate(48000.0)
        , mAlpha(0.0)
    {
        updateCoefficient();
    }

    /**
     * @brief Destructor
     */
    ~ParameterSmoother() = default;

    /**
     * @brief Set the sample rate
     * @param sampleRate Sample rate in Hz
     *
     * Must be called before processing audio.
     * Recalculates the smoothing coefficient based on sample rate.
     */
    void setSampleRate(double sampleRate) {
        mSampleRate = sampleRate;
        updateCoefficient();
    }

    /**
     * @brief Set smoothing time
     * @param smoothingTimeMs Smoothing time in milliseconds
     */
    void setSmoothingTime(float smoothingTimeMs) {
        mSmoothingTimeMs = smoothingTimeMs;
        updateCoefficient();
    }

    /**
     * @brief Set the target value
     * @param target Target value to smooth towards
     *
     * The smoother will gradually transition from current value to target.
     */
    void setTarget(float target) {
        mTargetValue = target;
    }

    /**
     * @brief Get the next smoothed value
     * @return Current smoothed value
     *
     * Call this once per audio sample to get the smoothed parameter value.
     */
    float getNext() {
        // One-pole IIR: y[n] = y[n-1] + alpha * (target - y[n-1])
        mCurrentValue += mAlpha * (mTargetValue - mCurrentValue);
        // Land exactly on the target; the filter alone never gets there
        if (std::abs(mTargetValue - mCurrentValue) < 1e-6)
            mCurrentValue = mTargetValue;
        return static_cast<float>(mCurrentValue);
    }

    /**
     * @brief Reset to a specific value immediately
     * @param value Value to reset to
     *
     * Sets both current and target values, causing no smoothing.
     */
    void reset(float value) {
        mCurrentValue = value;
        mTargetValue = value;
    }

    /**
     * @brief Check if currently smoothing
     * @return True if current value differs from target
     *
     * Returns false when the smoother has converged to the target value.
     */
    bool isSmoothing() const {
        // Consider converged if difference is very small (0.1%)
        const double epsilon = 0.001;
        return std::abs(mCurrentValue - mTargetValue) > epsilon;
    }

    /**
     * @brief Check if the value has landed exactly on the target
     */
    bool isSettled() const {
        return mCurrentValue == mTargetValue;
    }

    /**
     * @brief Get current value without advancing
     * @return Current value
     */
    float getCurrentValue() const {
        return static_cast<float>(mCurrentValue);
    }

    /**
     * @brief Get target value
     * @return Target value
     */
    float getTargetValue() const {
        return static_cast<float>(mTargetValue);
    }

private:
    /**
     * @brief Update the smoothing coefficient
     *
     * Calculates alpha based on smoothing time and sample rate.
     * alpha = 1 - exp(-1 / (tau * sampleRate))
     * where tau is the time constant in seconds.
     */
    void updateCoefficient() {
        if (mSampleRate <= 0.0 || mSmoothingTimeMs <= 0.0f) {
            mAlpha = 1.0;  // No smoothing
            return;
        }

        const double tau = mSmoothingTimeMs / 1000.0;
        mAlpha = 1.0 - std::exp(-1.0 / (tau * mSampleRate));
    }

    double mCurrentValue;       ///< Current smoothed value
    double mTargetValue;        ///< Target value to smooth towards
    float mSmoothingTimeMs;     ///< Smoothing time in milliseconds
    double mSampleRate;         ///< Sample rate in Hz
    double mAlpha;              ///< Smoothing coefficient
};

} // namespace SimplePanner
} // namespace Steinberg
