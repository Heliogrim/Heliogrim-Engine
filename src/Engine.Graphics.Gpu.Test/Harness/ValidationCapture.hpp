#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::test::gpu {
	/**
	 * @details Collects the warning and error messages of the validation layer for one instance.
	 */
	class ValidationCapture {
	public:
		/**
		 * @details Scope in which messages of one id are expected; the destructor ends the scope, even when unwinding.
		 */
		class ExpectedValidation {
		public:
			ExpectedValidation(ref<ValidationCapture> capture_, String id_);

			ExpectedValidation(ref<const ExpectedValidation>) = delete;

			~ExpectedValidation();

		public:
			ref<ExpectedValidation> operator=(ref<const ExpectedValidation>) = delete;

		private:
			ref<ValidationCapture> _capture;

		public:
			/**
			 * @returns The messages of the expected id captured so far.
			 */
			[[nodiscard]] Vector<String> messages() const;
		};

	public:
		/**
		 * @details Detached capture without a messenger; fed through `capture` directly.
		 */
		ValidationCapture() = default;

		explicit ValidationCapture(const vk::Instance instance_);

		ValidationCapture(ref<const ValidationCapture>) = delete;

		~ValidationCapture();

	public:
		ref<ValidationCapture> operator=(ref<const ValidationCapture>) = delete;

	private:
		vk::Instance _instance = nullptr;
		VkDebugUtilsMessengerEXT _messenger = VK_NULL_HANDLE;

		mutable std::mutex _mutex;
		Vector<String> _messages;
		String _expectedId;
		Vector<String> _expected;

	public:
		void clear() noexcept;

		/**
		 * @details Destroys the messenger and keeps the captured messages; required before the instance dies.
		 */
		void release() noexcept;

		[[nodiscard]] Vector<String> messages() const;

		/**
		 * @details Messages whose id equals `id_` go to the guard instead of the failing list; all others still fail the test.
		 */
		[[nodiscard]] ExpectedValidation expect(String id_);

	public:
		static VkBool32 VKAPI_CALL capture(
			const VkDebugUtilsMessageSeverityFlagBitsEXT severity_,
			const VkDebugUtilsMessageTypeFlagsEXT types_,
			const ptr<const VkDebugUtilsMessengerCallbackDataEXT> data_,
			const ptr<void> self_
		);
	};
}
