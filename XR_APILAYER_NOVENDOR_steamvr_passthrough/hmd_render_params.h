
#pragma once

class HMDRenderParams
{
public:

	inline bool IsValid() const
	{
		return m_bIsValid;
	}

	inline void SetValid()
	{
		m_bIsValid = true;
	}

	inline XrMatrix4x4f GetHMDViewToProjectionNDCMatrix(const ERenderEye eye) const
	{
		return eye == RenderEye_Left ? m_hmdViewToProjectionMatrixNDCLeft : m_hmdViewToProjectionMatrixNDCRight;
	}

	inline XrMatrix4x4f GetHMDViewToProjectionInfNormMatrix(const ERenderEye eye) const
	{
		return eye == RenderEye_Left ? m_hmdViewToProjectionMatrixInfNormLeft : m_hmdViewToProjectionMatrixInfNormRight;
	}

	inline XrMatrix4x4f GetHMDHeadToViewMatrix(const ERenderEye eye) const
	{
		return eye == RenderEye_Left ? m_hmdHeadToViewMatrixLeft : m_hmdHeadToViewMatrixRight;
	}

	inline float GetHMDIPD() const
	{
		XrMatrix4x4f transMatrix, invRightPose;

		XrMatrix4x4f_InvertRigidBody(&invRightPose, &m_hmdHeadToViewMatrixRight);
		XrMatrix4x4f_Multiply(&transMatrix, &m_hmdHeadToViewMatrixLeft, &invRightPose);

		XrVector3f dist, input = { 0,0,0 };

		XrMatrix4x4f_TransformVector3f(&dist, &transMatrix, &input);
		return XrVector3f_Length(&dist);
	}

	inline void SetHMDViewToProjectionNDCMatrix(const XrMatrix4x4f& matrix, const ERenderEye eye)
	{
		if (eye == RenderEye_Left)
		{
			m_hmdViewToProjectionMatrixNDCLeft = matrix;
		}
		else
		{
			m_hmdViewToProjectionMatrixNDCRight = matrix;	
		}
	}

	inline void SetHMDViewToProjectionInfNormMatrix(const XrMatrix4x4f& matrix, const ERenderEye eye)
	{
		if (eye == RenderEye_Left)
		{
			m_hmdViewToProjectionMatrixInfNormLeft = matrix;
		}
		else
		{
			m_hmdViewToProjectionMatrixInfNormRight = matrix;
		}
	}

	inline void SetHMDHeadToViewMatrix(const XrMatrix4x4f& matrix, const ERenderEye eye)
	{
		if (eye == RenderEye_Left)
		{
			m_hmdHeadToViewMatrixLeft = matrix;
		}
		else
		{
			m_hmdHeadToViewMatrixRight = matrix;
		}
	}

private:

	XrMatrix4x4f m_hmdViewToProjectionMatrixNDCLeft{};
	XrMatrix4x4f m_hmdViewToProjectionMatrixNDCRight{};

	XrMatrix4x4f m_hmdViewToProjectionMatrixInfNormLeft{};
	XrMatrix4x4f m_hmdViewToProjectionMatrixInfNormRight{};

	XrMatrix4x4f m_hmdHeadToViewMatrixLeft{};
	XrMatrix4x4f m_hmdHeadToViewMatrixRight{};

	bool m_bIsValid = false;
};

