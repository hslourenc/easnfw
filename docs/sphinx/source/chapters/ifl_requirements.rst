********************************
Inter-Firmware Link (IFL) Design
********************************

* When a firmware component sends a command through IFL, IFL shall try to
  deliver that command up to X times. If IFL receives an ACK, the command is
  considered to be delivered.
* Each delivery attempt shall wait up to X seconds before the next attempt.


When the IFL module receives a synchronous transaction request, the IFL module
shall:

#. Put a message in the IFL transmission message queue with a
   ``CONFIG_IFL_TX_SYNC_MSGQ_PUT_TIMEOUT``-milisecond timeout, including the
   following fields in the message data:

   * ``cmd``: the command to be sent through IFL
   * ``req_tid``: the requester thread ID
   * the transaction parameters passed by the requester:

      * ``max_attempts``: maximum number of transmission attemps
      * ``wait_for_response``: set if the IFL transmission thread should wait
        for the response, only applicable to commands that require a response
      * ``response_timeout``: the response timeout, only applicable to commands
        that require a response
   
   * fields for the IFL transmission thread to store the results of the
     transaction:

      * ``ack_timed_out``: set if none of the attempts were acknowledged
      * ``cmd_acked``: set if at least one of the attempts was acknowledged
      * ``cmd_accepted``: set if at least one the transmission atttempts
        received an acknowledgement status indicating that the command was
        accepted
      * ``response_timed_out``: set if none of the attempts got the expected
         response within ``response_timeout``, applicable only if the command
         requires a response and ``wait_for_response == true`` 
      * ``response``: set to the command response if at least one attempt
        received a response within ``response_timeout``, applicable only if the
        command requires a response and ``wait_for_response == true``

#. if putting the message in the message queue times out:

   #. return the request with a failure status indicating the occurred error

#. else:

   #. take a semaphore indicating that the IFL transmission thread started
      handling the message with a timeout of
      ``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT`` seconds
      (``CONFIG_IFL_TX_MSG_HANDLE_START_TIMEOUT`` is the time for the IFL
      transmission thread to finish handling other messages in the queue)
   #. if taking the semaphore times out:

      #. return the request with a failure status indicating the occurred error

   #. else:

      #. take a semaphore indicating that the the IFL transmission thread
         finished handling the message with a timeout of ``max_attempts *
         (response_timeout + CONFIG_IFL_ACK_TIMEOUT +
         CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN)``
         (``CONFIG_IFL_TX_MSG_HANDLE_FINISH_TIMEOUT_MARGIN`` is a margin to
         account for the execution of the logic involved in performing an IFL
         command transaction)
      #. if taking the semaphore times out:

         #. return the request with a success status and the results of the
            transaction
      
      #. else:

         #. return the request with a success status and the results of the
            transaction

When the IFL module receives an asynchronous transaction request, the IFL
module shall:

#. Put a message in the IFL transmission message queue with a
   ``CONFIG_IFL_TX_ASYNC_MSGQ_PUT_TIMEOUT``-milisecond timeout, including the
   following fields in the message data:

   * ``cmd``: the command to be sent through IFL
   * ``req_tid``: the requester thread ID
   * the transaction parameters passed by the requester:

      * ``max_attempts``: maximum number of transmission attemps
      * ``wait_for_response``: set if the IFL transmission thread should wait
        for the response, only applicable to commands that require a response
      * ``response_timeout``: the response timeout, only applicable to commands
        that require a response
   
   * fields for the IFL transmission thread to store the results of the
     transaction:

      * ``ack_timed_out``: set if none of the attempts were acknowledged
      * ``cmd_acked``: set if at least one of the attempts was acknowledged
      * ``cmd_accepted``: set if at least one the transmission atttempts
        received an acknowledgement status indicating that the command was
        accepted
      * ``response_timed_out``: set if none of the attempts got the expected
         response within ``response_timeout``, applicable only if the command
         requires a response and ``wait_for_response == true`` 
      * ``response``: set to the command response if at least one attempt
        received a response within ``response_timeout``, applicable only if the
        command requires a response and ``wait_for_response == true``

#. if putting the message in the message queue times out:

   #. return the request with a failure status indicating the occurred error

#. else:

   #. return the request with success status










#. if the command is acknowledged within ``CONFIG_IFL_ACK_TIMEOUT`` miliseconds
   and the ACK status indicates that the command was accepted:

   #. if the command requires a response:

      #. if the response is received within the response timeout passed in the
         request

         #. respond to the request with a success status

      #. else:

         #. increment ``ifl_cmd_retry_cnt``
         #. if ``ifl_cmd_retry_cnt`` is equal to the maximum number of attempts
            passed in the request:

            #. respond to the request with a failure status

         #. else:

            #. go to **Send IFL Command Loop**

#. if the command is acknowledged within ``CONFIG_IFL_ACK_TIMEOUT`` miliseconds
   and the ACK status indicates that the command was not accepted:

   #. respond to the request with a failure status indicating that the command
      was acknowledged but not accepted, together with the received ACK status

#. else (command not acknowledged):

   #. increment ``ifl_cmd_retry_cnt``
   #. if ``ifl_cmd_retry_cnt`` is equal to the maximum number of attempts
      passed in the request:
   
      #. respond to the request with a failure status indicating that the
         maximum number of retries for that command was met
   
   #. else:

      #. go to **Send IFL Command Loop**

