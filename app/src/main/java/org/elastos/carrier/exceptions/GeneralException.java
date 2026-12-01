package org.elastos.carrier.exceptions;

public class GeneralException extends CarrierException {
	protected GeneralException(int errorCode) {
		super(errorCode);
	}

	protected GeneralException(int errorCode, String message) {
		super(errorCode, message);
	}

	protected GeneralException(int errorCode, String message, Throwable cause) {
		super(errorCode, message, cause);
	}

	// Only available when API_LEVEL >= 24
	/*
	protected GeneralException(int errorCode, String message, Throwable cause, boolean enableSuppression, boolean writableStackTrace) {
		super(errorCode, message, cause, enableSuppression, writableStackTrace);
	}
	*/

	protected GeneralException(int errorCode, Throwable cause) {
		super(errorCode, cause);
	}

	@Override
	public int getFacility() {
		return FACILITY_GENERAL;
	}

	/** ERROR_NOT_FRIEND (0x24, carrier.h): the recipient's mailbox refused the message. */
	public static final int ERROR_NOT_FRIEND = 0x24;

	/** The full code, CARRIER_GENERAL_ERROR(ERROR_NOT_FRIEND) = 0x81000024. */
	public static final int NOT_FRIEND = 0x80000000 | (FACILITY_GENERAL << 24) | ERROR_NOT_FRIEND;

	/** True for the "no longer a friend" refusal (mailbox permits). */
	public static boolean isNotFriend(int errorCode) {
		return errorCode == NOT_FRIEND;
	}
}
