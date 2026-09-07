keep a montonic client id
new lcient conencts -- give him cient id
client leaves -- update the hash maps
keep map of id to buffer for msg -- process in a queue style for fifo time
if a user leaves -- delete from client to fd map but not from client to buffer map -- some msgs might still need to be processed -- process the msgs left -- now clear the buffer map entry

order matches -- if client still conenected -- send him msg -- else ignore stuff


split buffer on basis on \n chars and then eecute shit

maintian enum for allowed msgs per client/server 


maintain order book as map from price level to queues
one buy and one sell book


TODO:
orderbook
orderid
quit ka code check
clients ka code write