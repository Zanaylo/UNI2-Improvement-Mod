#pragma once

template <typename T>
class ComRef
{
public:
	ComRef() = default;
	ComRef(const ComRef&) = delete;
	ComRef& operator=(const ComRef&) = delete;

	ComRef(ComRef&& other) noexcept
		: m_object(other.m_object)
	{
		other.m_object = nullptr;
	}

	ComRef& operator=(ComRef&& other) noexcept
	{
		if (this == &other)
			return *this;

		Reset();
		m_object = other.m_object;
		other.m_object = nullptr;
		return *this;
	}

	static ComRef Share(T* object)
	{
		ComRef shared;
		shared.m_object = object;
		if (object != nullptr)
			object->AddRef();

		return shared;
	}

	~ComRef()
	{
		if (m_object != nullptr)
			m_object->Release();
	}

	void Reset()
	{
		if (m_object != nullptr)
			m_object->Release();

		m_object = nullptr;
	}

	T** Out()
	{
		Reset();
		return &m_object;
	}

	void** OutVoid()
	{
		Reset();
		return reinterpret_cast<void**>(&m_object);
	}

	T* Get() const
	{
		return m_object;
	}

	T* operator->() const
	{
		return m_object;
	}

	explicit operator bool() const
	{
		return m_object != nullptr;
	}

private:
	T* m_object = nullptr;
};
