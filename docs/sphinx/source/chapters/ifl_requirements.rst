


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

