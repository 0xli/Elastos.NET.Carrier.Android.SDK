package org.elastos.carrier;

/**
 * A {@link FriendMessageReceiptHandler} that also gets the reason for an
 * {@link ReceiptState#Error} receipt: the value of {@code carrier_get_error()}
 * read inside the native receipt callback, or 0 for other states.
 *
 * <p>Mailbox permits (native v6.2.0): an offline send refused by the
 * recipient's mailbox ends with {@code Error} and
 * {@link org.elastos.carrier.exceptions.GeneralException#NOT_FRIEND}
 * ("No longer a friend: the recipient's mailbox refused it"). The SDK does not
 * remove the friend; the app decides.
 *
 * <p>When a handler implements this interface, only
 * {@link #onReceipt(long, ReceiptState, int)} is called.
 */
public interface FriendMessageReceiptHandlerEx extends FriendMessageReceiptHandler {

	/**
	 * @param messageid  the message id returned by sendFriendMessage
	 * @param state      the receipt state
	 * @param errorCode  for {@code Error}, the full Carrier error code
	 *                   (e.g. {@code GeneralException.NOT_FRIEND}); otherwise 0
	 */
	void onReceipt(long messageid, ReceiptState state, int errorCode);
}
