********************************
Inter-Firmware Link (IFL) Design
********************************

* When a firmware component sends a command through IFL, IFL shall try to
  deliver that command up to X times. If IFL receives an ACK, the command is
  considered to be delivered.
* Each delivery attempt shall wait up to X seconds before the next attempt.


When the IFL module receives a transaction request, the IFL module shall:

#. if IFL transmission buffer is full ...
#. **Send IFL Command Loop**: add the command to the IFL transmission
   buffer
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

