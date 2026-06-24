#pragma once

#define _USE_MATH_DEFINES
#include <math.h>
#include <vector>
#include <algorithm>
#include <opencv2/core/matx.hpp>
#include <opencv2/core/quaternion.hpp>
#include <xr_linear.h>

#ifndef max
#define max(a,b) (((a) > (b)) ? (a) : (b))
#endif

#ifndef min
#define min(a,b) (((a) < (b)) ? (a) : (b))
#endif

// Z-Y-X order angles for correct yaw pitch roll
struct EulerAngles
{
    double X; // Yaw
    double Y; // Pitch
    double Z; // Roll
};

inline int DivRoundUp(int num, int den)
{
    return num / den + (((num % den) != 0) ? 1 : 0);
}

inline double RadToDeg(const double r)
{
    return r * 180.0 / M_PI;
}

inline double DegToRad(const double d)
{
    return d * M_PI / 180.0;
}

inline float RadToDeg(const float r)
{
    return r * 180.0f / (float)M_PI;
}

inline float DegToRad(const float d)
{
    return d * (float)M_PI / 180.0f;
}

inline EulerAngles HMDMatRotationToEuler(const vr::HmdMatrix34_t& R)
{
    double sy = sqrt(R.m[0][0] * R.m[0][0] + R.m[1][0] * R.m[1][0]);

    EulerAngles angles;
    if (sy > 1e-6)
    {
        angles.X = RadToDeg(atan2(R.m[2][1], R.m[2][2]));
        angles.Y = RadToDeg(atan2(-R.m[2][0], sy));
        angles.Z = RadToDeg(atan2(R.m[1][0], R.m[0][0]));
    }
    else
    {
        angles.X = RadToDeg(atan2(-R.m[1][2], R.m[1][1]));
        angles.Y = RadToDeg(atan2(-R.m[2][0], sy));
        angles.Z = RadToDeg(0.0);
    }

    return angles;
}

inline EulerAngles CVMatRotationToEuler(const cv::Mat& R)
{
    double sy = sqrt(R.at<double>(0, 0) * R.at<double>(0, 0) + R.at<double>(1, 0) * R.at<double>(1, 0));

    EulerAngles angles;
    if (sy > 1e-6)
    {
        angles.X = RadToDeg(atan2(R.at<double>(2, 1), R.at<double>(2, 2)));
        angles.Y= RadToDeg(atan2(-R.at<double>(2, 0), sy));
        angles.Z = RadToDeg(atan2(R.at<double>(1, 0), R.at<double>(0, 0)));
    }
    else
    {
        angles.X = RadToDeg(atan2(-R.at<double>(1, 2), R.at<double>(1, 1)));
        angles.Y = RadToDeg(atan2(-R.at<double>(2, 0), sy));
        angles.Z = RadToDeg(0.0);
    }

    return angles;
}

inline cv::Mat EulerToCVMatRotation(const EulerAngles angles)
{
    double rx = DegToRad(angles.X);
    double ry = DegToRad(angles.Y);
    double rz = DegToRad(angles.Z);

    cv::Mat X = (cv::Mat_<double>(3, 3) << 1, 0, 0, 0, cos(rx), -sin(rx), 0, sin(rx), cos(rx));
    cv::Mat Y = (cv::Mat_<double>(3, 3) << cos(ry), 0, sin(ry), 0, 1, 0, -sin(ry), 0, cos(ry));
    cv::Mat Z = (cv::Mat_<double>(3, 3) << cos(rz), -sin(rz), 0, sin(rz), cos(rz), 0, 0, 0, 1);

    return Z * Y * X;
}

inline XrMatrix4x4f EulerToXRMatRotation(const EulerAngles angles)
{
    float rx = DegToRad((float)angles.X);
    float ry = DegToRad((float)angles.Y);
    float rz = DegToRad((float)angles.Z);
    // TODO use consistent negation
    XrMatrix4x4f X = 
    { { 1, 0, 0, 0, 
        0, cos(rx), sin(rx), 0, 
        0, -sin(rx), cos(rx), 0, 
        0, 0, 0, 1 } };
    XrMatrix4x4f Y = 
    { { cos(ry), 0, -sin(ry), 0, 
        0, 1, 0, 0, 
        sin(ry), 0, cos(ry), 0,
        0, 0, 0, 1 } };
    XrMatrix4x4f Z = 
    { { cos(rz), sin(rz), 0, 0, 
        -sin(rz), cos(rz), 0, 0, 
        0, 0, 1, 0,
        0, 0, 0, 1} };

    XrMatrix4x4f ZY, ZYX;
    XrMatrix4x4f_Multiply(&ZY, &Y, &Z);
    XrMatrix4x4f_Multiply(&ZYX, &X, &ZY);
    return ZYX;
}

inline XrMatrix4x4f ToXRMatrix4x4(const vr::HmdMatrix44_t& input)
{
    XrMatrix4x4f output =
    {
        input.m[0][0], input.m[1][0], input.m[2][0], input.m[3][0],
        input.m[0][1], input.m[1][1], input.m[2][1], input.m[3][1],
        input.m[0][2], input.m[1][2], input.m[2][2], input.m[3][2],
        input.m[0][3], input.m[1][3], input.m[2][3], input.m[3][3]
    };
    return output;
}

inline XrMatrix4x4f ToXRMatrix4x4(const vr::HmdMatrix34_t& input)
{
    XrMatrix4x4f output =
    {
        input.m[0][0], input.m[1][0], input.m[2][0], 0,
        input.m[0][1], input.m[1][1], input.m[2][1], 0,
        input.m[0][2], input.m[1][2], input.m[2][2], 0,
        input.m[0][3], input.m[1][3], input.m[2][3], 1
    };
    return output;
}

inline XrMatrix4x4f ToXRMatrix4x4Inverted(const vr::HmdMatrix44_t& input)
{
    XrMatrix4x4f temp =
    {
        input.m[0][0], input.m[1][0], input.m[2][0], input.m[3][0],
        input.m[0][1], input.m[1][1], input.m[2][1], input.m[3][1],
        input.m[0][2], input.m[1][2], input.m[2][2], input.m[3][2],
        input.m[0][3], input.m[1][3], input.m[2][3], input.m[3][3]
    };
    XrMatrix4x4f output;
    XrMatrix4x4f_Invert(&output, &temp);
    return output;
}


inline XrMatrix4x4f ToXRMatrix4x4Inverted(const vr::HmdMatrix34_t& input)
{
    XrMatrix4x4f temp =
    {
        input.m[0][0], input.m[1][0], input.m[2][0], 0,
        input.m[0][1], input.m[1][1], input.m[2][1], 0,
        input.m[0][2], input.m[1][2], input.m[2][2], 0,
        input.m[0][3], input.m[1][3], input.m[2][3], 1
    };
    XrMatrix4x4f output;
    XrMatrix4x4f_Invert(&output, &temp);
    return output;
}


inline XrMatrix4x4f CVMatToXrMatrix(const cv::Mat& inMatrix)
{
    XrMatrix4x4f outMatrix;
    XrMatrix4x4f_CreateIdentity(&outMatrix);
    for (int y = 0; y < inMatrix.rows; y++)
    {
        for (int x = 0; x < inMatrix.cols; x++)
        {
            outMatrix.m[x + y * 4] = (float)inMatrix.at<double>(y, x);
        }
    }
    return outMatrix;
}

// Changes basis between [Y=Up, -Z=Forward] and [-Y=Up, Z=Forward]
inline XrMatrix4x4f ChangeBasisToFromOpenCV(const XrMatrix4x4f& inMatrix)
{
    XrMatrix4x4f tempMatrix, rotateX180Matrix, outMatrix;

    XrMatrix4x4f_CreateRotation(&rotateX180Matrix, 180.0f, 0.0f, 0.0f);

    XrMatrix4x4f_Multiply(&outMatrix, &inMatrix, &rotateX180Matrix);
    XrMatrix4x4f_Multiply(&tempMatrix, &rotateX180Matrix, &outMatrix);

    XrMatrix4x4f_Transpose(&outMatrix, &tempMatrix);

    return outMatrix;
}
